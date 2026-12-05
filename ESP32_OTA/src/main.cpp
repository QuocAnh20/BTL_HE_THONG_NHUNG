#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <HardwareSerial.h>

extern const uint8_t indexHtmlStart[] asm("_binary_src_index_html_start");
extern const uint8_t indexHtmlEnd[]   asm("_binary_src_index_html_end");

// ==================== CẤU HÌNH HỆ THỐNG ====================
#define WIFI_SSID             "STM32_OTA_ESP32"
#define WIFI_PASSWORD         "stm32ota123"
#define FIRMWARE_PATH         "/firmware.bin"
#define TEMP_FIRMWARE_PATH    "/firmware.tmp"

#define STM32_UART_BAUD       115200
#define STM32_UART_TX_PIN     17      // TX2 -> STM32 PA10
#define STM32_UART_RX_PIN     16      // RX2 <- STM32 PA9
#define STM32_BOOT0_PIN       4       // HIGH: Bootloader, LOW: App
#define STM32_NRST_PIN        5       // Open-drain reset

#define STM32_ACK             0x79
#define STM32_NACK            0x1F
#define STM32_SYNC_BYTE       0x7F

#define APP_FLASH_ADDRESS     0x08000000UL
#define APP_FLASH_SIZE        0x00010000UL  // 64 KB (Đổi thành 0x20000UL nếu chip 128 KB)
#define STM32_FLASH_PAGE_SIZE 1024UL
#define STM32_DEVICE_ID       0x0410        // STM32F103C8/CB
#define STM32_RAM_START       0x20000000UL
#define STM32_RAM_END         0x20005000UL
#define STM32_BLOCK_SIZE      256

// ==================== ĐỐI TƯỢNG & BIẾN TOÀN CỤC ====================
WebServer server(80);
HardwareSerial STM32UART(2);
SemaphoreHandle_t jobMutex = nullptr;
bool littlefsReady = false;

enum JobState { JOB_IDLE = 0, JOB_RUNNING, JOB_OK, JOB_FAIL };
enum JobType  { JOB_TEST = 0, JOB_FLASH_RUN, JOB_RUN };

struct {
    File file;
    bool inProgress = false, failed = false, success = false;
    size_t bytes = 0;
    String error;
} up;

struct {
    bool present = false, vectorOk = false;
    uint32_t size = 0, crc = 0, sp = 0, reset = 0;
} fw;

struct {
    volatile JobState state = JOB_IDLE;
    volatile int progress = 0;
    String stage = "Idle", log;
} job;

static inline void LockJob()   { xSemaphoreTake(jobMutex, portMAX_DELAY); }
static inline void UnlockJob() { xSemaphoreGive(jobMutex); }

void SetStage(const char *stage, int progress) {
    LockJob(); job.stage = stage; job.progress = progress; UnlockJob();
}

void STM32_Log(const String &msg) {
    Serial.println(msg);
    LockJob(); job.log += msg + '\n'; UnlockJob();
}

// ==================== GIAO TIẾP UART & BOOTLOADER ====================
void STM32_ClearRx() { while (STM32UART.available()) STM32UART.read(); }

void STM32_Reset(bool toBootloader) {
    STM32_Log(toBootloader ? "[BOOT] Resetting into ROM Bootloader" : "[RUN] Resetting into App");
    STM32UART.flush();
    digitalWrite(STM32_BOOT0_PIN, toBootloader ? HIGH : LOW);
    delay(50);
    digitalWrite(STM32_NRST_PIN, LOW);
    delay(100);
    digitalWrite(STM32_NRST_PIN, HIGH);
    delay(toBootloader ? 300 : 100);
    STM32_ClearRx();
}

bool STM32_WaitACK(const char *stage, uint32_t timeout = 2000) {
    uint32_t start = millis();
    while ((millis() - start) < timeout) {
        if (STM32UART.available()) {
            uint8_t b = STM32UART.read();
            if (b == STM32_ACK) return true;
            if (b == STM32_NACK) { Serial.printf("[NACK] %s\n", stage); return false; }
        }
        delay(1);
    }
    Serial.printf("[TIMEOUT] %s\n", stage);
    return false;
}

bool STM32_ReadExact(uint8_t *buf, size_t len, uint32_t timeout = 5000) {
    size_t got = 0;
    uint32_t last = millis();
    while (got < len) {
        if (STM32UART.available()) {
            buf[got++] = (uint8_t)STM32UART.read();
            last = millis();
        } else if ((millis() - last) > timeout) return false;
        else delay(1);
    }
    return true;
}

bool STM32_SendCmd(uint8_t cmd, const char *name) {
    uint8_t pkt[2] = { cmd, (uint8_t)(cmd ^ 0xFF) };
    STM32UART.write(pkt, 2);
    STM32UART.flush();
    return STM32_WaitACK(name);
}

bool STM32_SendAddress(uint32_t addr) {
    uint8_t pkt[5] = {
        (uint8_t)(addr >> 24), (uint8_t)(addr >> 16),
        (uint8_t)(addr >> 8),  (uint8_t)addr, 0
    };
    pkt[4] = pkt[0] ^ pkt[1] ^ pkt[2] ^ pkt[3];
    STM32UART.write(pkt, 5);
    STM32UART.flush();
    return STM32_WaitACK("ADDR", 5000);
}

bool STM32_SYNC() {
    STM32_Log("[SYNC] Sending 0x7F...");
    STM32_ClearRx();
    for (int i = 0; i < 3; i++) {
        STM32UART.write(STM32_SYNC_BYTE);
        STM32UART.flush();
        if (STM32_WaitACK("SYNC", 3000)) { STM32_Log("[SYNC] OK"); return true; }
        delay(200);
    }
    STM32_Log("[SYNC] FAILED");
    return false;
}

bool STM32_GetID() {
    uint8_t n, data[16];
    if (!STM32_SendCmd(0x02, "GET_ID") || !STM32_ReadExact(&n, 1, 2000) || n < 1 || n > 15) return false;
    if (!STM32_ReadExact(data, n + 1) || !STM32_WaitACK("ID_DATA")) return false;

    uint16_t id = ((uint16_t)data[n - 1] << 8) | data[n];
    STM32_Log("[GET ID] 0x" + String(id, HEX));
    return (id == STM32_DEVICE_ID);
}

bool STM32_EraseForImage(uint32_t imageSize) {
    uint32_t pages = (imageSize + STM32_FLASH_PAGE_SIZE - 1) / STM32_FLASH_PAGE_SIZE;
    if (pages == 0 || pages > 128) return false;

    STM32_Log("[ERASE] Erasing " + String(pages) + " pages...");
    if (!STM32_SendCmd(0x43, "ERASE")) return false;

    uint8_t pkt[130], csum = (uint8_t)(pages - 1);
    pkt[0] = csum;
    for (uint32_t p = 0; p < pages; p++) {
        pkt[p + 1] = (uint8_t)p;
        csum ^= pkt[p + 1];
    }
    pkt[pages + 1] = csum;

    STM32UART.write(pkt, pages + 2);
    STM32UART.flush();
    return STM32_WaitACK("ERASE_DATA", 60000);
}

bool STM32_ReadMemory(uint32_t addr, uint8_t *buf, uint16_t len) {
    if (len == 0 || len > 256 || !STM32_SendCmd(0x11, "READ") || !STM32_SendAddress(addr)) return false;
    uint8_t pkt[2] = { (uint8_t)(len - 1), (uint8_t)((len - 1) ^ 0xFF) };
    STM32UART.write(pkt, 2);
    STM32UART.flush();
    return STM32_WaitACK("READ_LEN", 5000) && STM32_ReadExact(buf, len, 5000);
}

bool STM32_WriteMemory(uint32_t addr, const uint8_t *data, uint16_t len) {
    if (len == 0 || len > 256 || (addr & 3) || (len & 3)) return false;
    if (!STM32_SendCmd(0x31, "WRITE") || !STM32_SendAddress(addr)) return false;

    uint8_t pkt[258], csum = (uint8_t)(len - 1);
    pkt[0] = csum;
    for (uint16_t i = 0; i < len; i++) {
        pkt[i + 1] = data[i];
        csum ^= data[i];
    }
    pkt[len + 1] = csum;

    STM32UART.write(pkt, len + 2);
    STM32UART.flush();
    return STM32_WaitACK("WRITE_DATA", 5000);
}

// ==================== CRC32 & FIRMWARE HELPER ====================
uint32_t CRC32_Update(uint32_t crc, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++) crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320UL : (crc >> 1);
    }
    return crc;
}

bool CRC32_File(File &f, uint32_t &res) {
    if (!f.seek(0)) return false;
    uint8_t buf[512];
    uint32_t crc = 0xFFFFFFFFUL, rem = f.size();
    while (rem > 0) {
        size_t n = rem > sizeof(buf) ? sizeof(buf) : rem;
        if (f.read(buf, n) != n) return false;
        crc = CRC32_Update(crc, buf, n);
        rem -= n;
    }
    res = crc ^ 0xFFFFFFFFUL;
    return f.seek(0);
}

bool LoadBlock(File &f, uint32_t offset, uint16_t len, uint32_t fSize, uint8_t *buf) {
    memset(buf, 0xFF, len);
    if (offset >= fSize) return true;
    size_t act = (fSize - offset < len) ? (fSize - offset) : len;
    return f.seek(offset) && (f.read(buf, act) == act);
}

static inline uint32_t LE32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool VectorTable_Check(uint32_t sp, uint32_t rst, uint32_t imgSize, const char **why = nullptr) {
    const char *err = nullptr;
    uint32_t addr = rst & ~1UL;
    if (imgSize > APP_FLASH_SIZE) imgSize = APP_FLASH_SIZE;

    if (sp < STM32_RAM_START || sp > STM32_RAM_END) err = "Invalid SP (not in RAM)";
    else if ((rst & 1) == 0) err = "Reset vector not Thumb";
    else if (addr < APP_FLASH_ADDRESS || addr >= APP_FLASH_ADDRESS + imgSize) err = "Reset vector outside image";

    if (why) *why = err;
    return err == nullptr;
}

void Firmware_Refresh() {
    fw = {};
    if (!littlefsReady || !LittleFS.exists(FIRMWARE_PATH)) return;
    File f = LittleFS.open(FIRMWARE_PATH, "r");
    if (!f) return;

    fw.size = f.size();
    fw.present = fw.size > 0;
    if (fw.present) {
        CRC32_File(f, fw.crc);
        uint8_t v[8];
        if (fw.size >= 8 && f.seek(0) && f.read(v, 8) == 8) {
            fw.sp = LE32(v);
            fw.reset = LE32(v + 4);
            fw.vectorOk = VectorTable_Check(fw.sp, fw.reset, fw.size);
        }
    }
    f.close();
}

// ==================== QUY TRÌNH NẠP & CHẠY STM32 ====================
bool STM32_FlashApp(bool runAfter) {
    STM32_Log(runAfter ? "=== FLASH & RUN ===" : "=== FLASH ONLY ===");
    SetStage("Checking firmware", 2);

    File f = LittleFS.open(FIRMWARE_PATH, "r");
    if (!f) { STM32_Log("[ERROR] Cannot open firmware"); return false; }

    uint32_t fSize = f.size(), padded = (fSize + 3UL) & ~3UL, srcCRC = 0;
    if (fSize == 0 || padded > APP_FLASH_SIZE || (runAfter && !fw.vectorOk) || !CRC32_File(f, srcCRC)) {
        STM32_Log("[ERROR] Invalid firmware size/vector/CRC");
        f.close(); return false;
    }

    SetStage("Connecting bootloader", 5);
    STM32_Reset(true);
    if (!STM32_SYNC() || !STM32_GetID()) { f.close(); return false; }

    SetStage("Erasing flash", 12);
    uint8_t eraseCheck[16];
    if (!STM32_EraseForImage(padded) || !STM32_ReadMemory(APP_FLASH_ADDRESS, eraseCheck, 16)) {
        f.close(); return false;
    }
    for (uint8_t b : eraseCheck) {
        if (b != 0xFF) { STM32_Log("[ERROR] Erase verify failed"); f.close(); return false; }
    }

    // Write (25% -> 70%)
    uint8_t bufW[STM32_BLOCK_SIZE], bufR[STM32_BLOCK_SIZE];
    for (uint32_t off = 0; off < padded; off += STM32_BLOCK_SIZE) {
        SetStage("Writing flash", 25 + (int)((uint64_t)off * 45 / padded));
        uint16_t len = (padded - off > STM32_BLOCK_SIZE) ? STM32_BLOCK_SIZE : (padded - off);
        if (!LoadBlock(f, off, len, fSize, bufW) || !STM32_WriteMemory(APP_FLASH_ADDRESS + off, bufW, len)) {
            STM32_Log("[ERROR] Write failed at 0x" + String(off, HEX));
            f.close(); return false;
        }
    }

    // Verify (70% -> 95%)
    uint32_t readCRC = 0xFFFFFFFFUL;
    for (uint32_t off = 0; off < padded; off += STM32_BLOCK_SIZE) {
        SetStage("Verifying flash", 70 + (int)((uint64_t)off * 25 / padded));
        uint16_t len = (padded - off > STM32_BLOCK_SIZE) ? STM32_BLOCK_SIZE : (padded - off);
        if (!LoadBlock(f, off, len, fSize, bufW) || !STM32_ReadMemory(APP_FLASH_ADDRESS + off, bufR, len) || memcmp(bufW, bufR, len) != 0) {
            STM32_Log("[ERROR] Verify mismatch at 0x" + String(off, HEX));
            f.close(); return false;
        }
        uint32_t act = (fSize - off > len) ? len : (fSize - off);
        readCRC = CRC32_Update(readCRC, bufR, act);
    }
    f.close();

    if ((readCRC ^ 0xFFFFFFFFUL) != srcCRC) { STM32_Log("[ERROR] CRC32 mismatch"); return false; }
    STM32_Log("[PASS] VERIFY & CRC32 OK (" + String(srcCRC, HEX) + ")");

    if (runAfter) {
        SetStage("Starting app", 96);
        STM32_Reset(false);
    }
    return true;
}

bool STM32_RunOnly() {
    SetStage("Connecting bootloader", 10);
    STM32_Reset(true);
    if (!STM32_SYNC() || !STM32_GetID()) return false;

    uint8_t v[8];
    const char *why = nullptr;
    if (!STM32_ReadMemory(APP_FLASH_ADDRESS, v, 8) || !VectorTable_Check(LE32(v), LE32(v + 4), APP_FLASH_SIZE, &why)) {
        STM32_Log(String("[ERROR] Invalid app: ") + (why ? why : "Read failed"));
        return false;
    }
    SetStage("Starting app", 96);
    STM32_Reset(false);
    return true;
}

// ==================== BACKGROUND TASK & WEB API ====================
void JobTask(void *arg) {
    JobType type = (JobType)(intptr_t)arg;
    bool ok = (type == JOB_TEST) ? STM32_FlashApp(false) :
              (type == JOB_FLASH_RUN) ? STM32_FlashApp(true) : STM32_RunOnly();

    SetStage(ok ? "Completed" : "Failed", ok ? 100 : job.progress);
    job.state = ok ? JOB_OK : JOB_FAIL;
    vTaskDelete(NULL);
}

void HandleStartJob(JobType type, bool needFw) {
    if (needFw && !fw.present) {
        server.send(400, "application/json", "{\"ok\":false,\"error\":\"No firmware\"}");
        return;
    }
    if (job.state == JOB_RUNNING || up.inProgress) {
        server.send(409, "application/json", "{\"ok\":false,\"error\":\"Busy\"}");
        return;
    }
    LockJob(); job.log = ""; job.stage = "Starting"; job.progress = 0; UnlockJob();
    job.state = JOB_RUNNING;
    xTaskCreate(JobTask, "stm32job", 8192, (void *)(intptr_t)type, 1, NULL);
    server.send(202, "application/json", "{\"ok\":true}");
}

void HandleApiStatus() {
    LockJob();
    String stage = job.stage;
    UnlockJob();

    char json[512];
    snprintf(json, sizeof(json),
        "{\"uptime\":%lu,\"heap\":%u,\"clients\":%u,\"fsReady\":%s,\"fsTotal\":%u,\"fsUsed\":%u,"
        "\"target\":{\"device\":\"STM32F103C8T6\",\"address\":\"0x08000000\",\"maxSize\":%lu},"
        "\"firmware\":{\"present\":%s,\"size\":%lu,\"crc\":\"%08lX\",\"vectorOk\":%s,\"sp\":\"0x%08lX\",\"reset\":\"0x%08lX\"},"
        "\"job\":{\"state\":%d,\"progress\":%d,\"stage\":\"%s\"}}",
        millis() / 1000, ESP.getFreeHeap(), WiFi.softAPgetStationNum(),
        littlefsReady ? "true" : "false",
        littlefsReady ? (unsigned)LittleFS.totalBytes() : 0,
        littlefsReady ? (unsigned)LittleFS.usedBytes() : 0,
        (unsigned long)APP_FLASH_SIZE,
        fw.present ? "true" : "false", (unsigned long)fw.size, (unsigned long)fw.crc,
        fw.vectorOk ? "true" : "false", (unsigned long)fw.sp, (unsigned long)fw.reset,
        (int)job.state, (int)job.progress, stage.c_str());

    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
}

void HandleApiLog() {
    size_t from = server.hasArg("from") ? server.arg("from").toInt() : 0;
    LockJob();
    size_t total = job.log.length();
    String chunk = job.log.substring(from > total ? 0 : from);
    String stage = job.stage;
    UnlockJob();

    server.sendHeader("Cache-Control", "no-store");
    server.sendHeader("X-Total", String(total));
    server.sendHeader("X-State", String((int)job.state));
    server.sendHeader("X-Progress", String((int)job.progress));
    server.sendHeader("X-Stage", stage);
    server.send(200, "text/plain", chunk);
}

void HandleFileUpload() {
    HTTPUpload &u = server.upload();
    if (u.status == UPLOAD_FILE_START) {
        up.file.close();
        up.inProgress = true;
        up.failed = false;
        up.success = false;
        up.bytes = 0;
        up.error = "";
        String fn = u.filename; fn.toLowerCase();
        if (job.state == JOB_RUNNING || !fn.endsWith(".bin") || !littlefsReady) {
            up.failed = true; up.error = "Invalid file or busy";
        } else {
            LittleFS.remove(TEMP_FIRMWARE_PATH);
            up.file = LittleFS.open(TEMP_FIRMWARE_PATH, "w");
            if (!up.file) { up.failed = true; up.error = "Open temp failed"; }
        }
    } else if (u.status == UPLOAD_FILE_WRITE && !up.failed && up.file) {
        if (up.bytes + u.currentSize > APP_FLASH_SIZE || up.file.write(u.buf, u.currentSize) != u.currentSize) {
            up.failed = true; up.error = "Size exceeded or write error";
            up.file.close();
        } else up.bytes += u.currentSize;
    } else if (u.status == UPLOAD_FILE_END) {
        if (up.file) up.file.close();
        if (!up.failed && up.bytes > 0) {
            LittleFS.remove(FIRMWARE_PATH);
            if (LittleFS.rename(TEMP_FIRMWARE_PATH, FIRMWARE_PATH)) {
                Firmware_Refresh();
                up.success = true;
            }
        }
        if (!up.success) { LittleFS.remove(TEMP_FIRMWARE_PATH); up.failed = true; }
        up.inProgress = false;
    } else if (u.status == UPLOAD_FILE_ABORTED) {
        if (up.file) up.file.close();
        LittleFS.remove(TEMP_FIRMWARE_PATH);
        up.failed = true; up.inProgress = false; up.error = "Aborted";
    }
}

// ==================== SETUP & LOOP ====================
void setup() {
    Serial.begin(115200);
    jobMutex = xSemaphoreCreateMutex();

    STM32UART.begin(STM32_UART_BAUD, SERIAL_8E1, STM32_UART_RX_PIN, STM32_UART_TX_PIN);
    pinMode(STM32_BOOT0_PIN, OUTPUT);
    digitalWrite(STM32_BOOT0_PIN, LOW);
    pinMode(STM32_NRST_PIN, OUTPUT_OPEN_DRAIN);
    digitalWrite(STM32_NRST_PIN, HIGH);

    WiFi.mode(WIFI_AP);
    WiFi.softAP(WIFI_SSID, WIFI_PASSWORD);

    littlefsReady = LittleFS.begin(true);
    if (littlefsReady) Firmware_Refresh();

    server.on("/", HTTP_GET, []() {
        size_t len = indexHtmlEnd - indexHtmlStart;
        if (len > 0 && indexHtmlStart[len - 1] == 0) len--;
        server.sendHeader("Cache-Control", "no-cache");
        server.send_P(200, "text/html", (const char *)indexHtmlStart, len);
    });
    server.on("/api/status", HTTP_GET, HandleApiStatus);
    server.on("/api/log", HTTP_GET, HandleApiLog);
    server.on("/api/test", HTTP_POST, []() { HandleStartJob(JOB_TEST, true); });
    server.on("/api/flash-run", HTTP_POST, []() { HandleStartJob(JOB_FLASH_RUN, true); });
    server.on("/api/run", HTTP_POST, []() { HandleStartJob(JOB_RUN, false); });
    server.on("/api/reset", HTTP_POST, []() {
        if (job.state == JOB_RUNNING) { server.send(409, "application/json", "{\"ok\":false,\"error\":\"Busy\"}"); return; }
        STM32_Reset(false);
        server.send(200, "application/json", "{\"ok\":true}");
    });
    server.on("/api/delete-firmware", HTTP_POST, []() {
        if (job.state == JOB_RUNNING || up.inProgress) { server.send(409, "application/json", "{\"ok\":false,\"error\":\"Busy\"}"); return; }
        LittleFS.remove(FIRMWARE_PATH);
        Firmware_Refresh();
        server.send(200, "application/json", "{\"ok\":true}");
    });
    server.on("/api/upload", HTTP_POST, []() {
        char res[128];
        if (up.success) snprintf(res, sizeof(res), "{\"ok\":true,\"size\":%u,\"crc\":\"%08lX\"}", (unsigned)up.bytes, (unsigned long)fw.crc);
        else snprintf(res, sizeof(res), "{\"ok\":false,\"error\":\"%s\"}", up.error.length() ? up.error.c_str() : "Upload failed");
        server.send(up.success ? 200 : 500, "application/json", res);
    }, HandleFileUpload);
    server.onNotFound([]() { server.send(404, "text/plain", "404"); });

    server.begin();
    Serial.println("[READY] http://192.168.4.1");
}

void loop() {
    server.handleClient();
    delay(2);
}