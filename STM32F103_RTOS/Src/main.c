#include "stm32f10x.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "event_groups.h"
#include <string.h>
#include <stdint.h>

#include "i2c_oled.h"
#include "keypad.h"
#include "rc522.h"
#include "servo.h"
#include "store.h"
#include "led.h"

/* ==================== CAU HINH ==================== */
#define SERVO_GOC_DONG              0
#define SERVO_GOC_MO                90

#define THOI_GIAN_MO_MS             3000
#define THOI_GIAN_DONG_MS           1000
#define SO_LAN_SAI_TOI_DA           3
#define THOI_GIAN_KHOA_MS           10000
#define THOI_GIAN_BAO_SAI_MS        2000
#define THOI_GIAN_THONG_BAO_MS      1500
#define THOI_GIAN_ADMIN_MS          800
#define THOI_GIAN_LOI_MK_MS         1300
#define THOI_GIAN_KHOI_DONG_MS      1500

#define TIMEOUT_NHAP_MS             10000
#define TIMEOUT_MENU_MS             30000
#define CHO_PHEP_DANG_KY_THE_DAU    1

#define KEYPAD_LOOP_MS              20
#define RFID_LOOP_MS                100
#define DISPLAY_LOOP_MS             20

#define KEYPAD_SETTLE_LOOPS         (300  / KEYPAD_LOOP_MS)
#define RC522_RETRY_LOOPS           (2000 / RFID_LOOP_MS)
#define RFID_COOLDOWN_LOOPS         (500  / RFID_LOOP_MS)
#define RC522_CHECK_LOOPS           (5000 / RFID_LOOP_MS)
#define OLED_POWERUP_LOOPS          (100  / DISPLAY_LOOP_MS)
#define LED_PERIOD_LOOPS            (100  / DISPLAY_LOOP_MS)

#define OLED_LINE_MAX_CHARS         21
#define OLED_LINE_BUFFER_SIZE       (OLED_LINE_MAX_CHARS + 1)

#define EVT_BIT_KEYPAD              (1UL << 0)
#define EVT_BIT_RFID                (1UL << 1)
#define EVT_BIT_ALL_INPUT           (EVT_BIT_KEYPAD | EVT_BIT_RFID)

#define RC522_REG_VERSION_ADDR      0x37

/* ==================== KIEU DU LIEU ==================== */
typedef uint8_t Source_t;

#define INPUT_SOURCE_KEYPAD         0
#define INPUT_SOURCE_RFID           1

typedef struct {
    Source_t      source;
    uint8_t       keyValue;
    uint8_t       cardUid[4];
} Event_t;

typedef struct {
    char title[OLED_LINE_BUFFER_SIZE];
    char text1[OLED_LINE_BUFFER_SIZE];
    char text2[OLED_LINE_BUFFER_SIZE];
    char hint[OLED_LINE_BUFFER_SIZE];
} DisplayMessage_t;

typedef enum {
    ACCESS_IDLE = 0,
    ACCESS_PASSWORD_INPUT,
    ACCESS_ADMIN_MENU,
    ACCESS_ADD_CARD,
    ACCESS_DELETE_CARD,
    ACCESS_CHANGE_PASSWORD_SELECT,
    ACCESS_CHANGE_PASSWORD_INPUT,

    /* Giữ nhóm trạng thái bận phía sau nhóm trạng thái nhập liệu. */
    ACCESS_STARTUP,
    ACCESS_SHOW_MESSAGE,
    ACCESS_DOOR_OPEN,
    ACCESS_DOOR_CLOSING,
    ACCESS_WRONG_ATTEMPT,
    ACCESS_TEMPORARY_LOCK
} AccessState_t;

/* ==================== BIEN TOAN CUC ==================== */
static QueueHandle_t      xQueue;
static QueueHandle_t      xDisplayQueue;
static EventGroupHandle_t xEventGroup;

static volatile uint16_t alarmTimeRemainingMs = 0;
static volatile uint8_t  rfidReaderReady = 0;

static AccessState_t accessState;
static AccessState_t stateAfterMessage;
static TickType_t    stateDeadline;

static char    passwordBuffer[STORE_PW_MAX + 1];
static uint8_t passwordLength;
static uint8_t passwordAccountToChange;
static uint8_t failedAccessCount;

/* ==================== HAM THOI GIAN & TRANG THAI ==================== */
/* Phép trừ unsigned vẫn an toàn khi tick bị tràn. */
static TickType_t GetRemainingTicks(TickType_t deadlineTick){
    TickType_t remainingTicks = deadlineTick - xTaskGetTickCount();
    return (remainingTicks > (portMAX_DELAY >> 1)) ? 0 : remainingTicks;
}

static void SetStateTimeout(uint32_t durationMs){
    stateDeadline = xTaskGetTickCount() + pdMS_TO_TICKS(durationMs);
}

static uint8_t IsSystemBusy(AccessState_t s){
    /* Dựa vào thứ tự enum: mọi trạng thái từ ACCESS_STARTUP trở đi đều bận. */
    return (s >= ACCESS_STARTUP) ? 1 : 0;
}

static void ClearPendingInputEvents(void){
    /* Xóa cả dữ liệu queue lẫn cờ đánh thức để không xử lý sự kiện cũ. */
    xQueueReset(xQueue);
    xEventGroupClearBits(xEventGroup, EVT_BIT_ALL_INPUT);
}

static void ClearPassword(void){
    passwordLength = 0;
    passwordBuffer[0] = '\0';
}

static void StartLedAlarm(uint16_t durationMs){
    alarmTimeRemainingMs = durationMs;
}

/* ==================== HAM OLED ==================== */
static void Display_CopyLine(char *dst, const char *src){
    uint8_t i = 0;
    while (i < OLED_LINE_MAX_CHARS && src[i] != '\0'){
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static void Display_Show4(const char *title, const char *text1,
                          const char *text2, const char *hint){
    DisplayMessage_t msg;
    Display_CopyLine(msg.title, title);
    Display_CopyLine(msg.text1, text1);
    Display_CopyLine(msg.text2, text2);
    Display_CopyLine(msg.hint, hint);
    xQueueSend(xDisplayQueue, &msg, 0);
}

static void Display_Show(const char *text1, const char *text2){
    Display_Show4("", text1, text2, "");
}

static void ShowIdleScreen(void){
    Display_Show4("KHOA CUA RFID", "Quet the mo cua", "hoac nhap MK + #", "");
}

static void ShowAdminMenu(void){
    Display_Show4("MENU QUAN TRI", "1 Them the  2 Xoa", "3 Doi mat khau", "D: Thoat");
}

static void ShowPasswordInput(const char *title){
    char stars[STORE_PW_MAX + 1];
    memset(stars, '*', passwordLength);
    stars[passwordLength] = '\0';
    Display_Show4(title, stars, "", "#:OK  *:Xoa  D:Huy");
}

static void ShowNewPasswordScreen(void){
    if (passwordAccountToChange == PW_ADMIN){
        ShowPasswordInput("MK ADMIN MOI");
    } else {
        ShowPasswordInput("MK USER MOI");
    }
}

static void NumberToString(uint8_t number, char *out){
    if (number >= 10){
        *out++ = (char)('0' + number / 10);
    }
    *out++ = (char)('0' + number % 10);
    *out = '\0';
}

/* ==================== DIEU HUONG TRANG THAI ==================== */
static void ReturnToIdle(void){
    ClearPassword();
    accessState = ACCESS_IDLE;
    ShowIdleScreen();
}

static void RefreshStateTimeout(void){
    if (accessState == ACCESS_IDLE || IsSystemBusy(accessState)){
        return;
    }

    if (accessState == ACCESS_PASSWORD_INPUT){
        SetStateTimeout(TIMEOUT_NHAP_MS);
    } else {
        SetStateTimeout(TIMEOUT_MENU_MS);
    }
}

/* Hiển thị thông báo không chặn task; hết hạn sẽ chuyển trạng thái. */
static void ShowTemporaryMessage(const char *title, const char *text,
                                 uint32_t durationMs, AccessState_t nextState){
    Display_Show(title, text);
    stateAfterMessage = nextState;
    accessState = ACCESS_SHOW_MESSAGE;
    SetStateTimeout(durationMs);
}

static void EnterNextState(AccessState_t next){
    if (next == ACCESS_ADMIN_MENU){
        ClearPassword();
        accessState = ACCESS_ADMIN_MENU;
        ShowAdminMenu();
    } else if (next == ACCESS_CHANGE_PASSWORD_INPUT){
        accessState = ACCESS_CHANGE_PASSWORD_INPUT;
        ShowNewPasswordScreen();
    } else {
        ReturnToIdle();
    }
    RefreshStateTimeout();
}

/* ==================== CUA / BAO SAI ==================== */
static void OpenDoor(const char *message){
    failedAccessCount = 0;
    ClearPassword();
    Display_Show(message, "CUA DANG MO");
    Servo_Write(SERVO_GOC_MO);
    accessState = ACCESS_DOOR_OPEN;
    SetStateTimeout(THOI_GIAN_MO_MS);
}

static void HandleWrongAccess(const char *message){
    ClearPassword();
    failedAccessCount++;

    if (failedAccessCount >= SO_LAN_SAI_TOI_DA){
        Display_Show("BI KHOA TAM THOI", "Cho 10 giay...");
        StartLedAlarm(THOI_GIAN_KHOA_MS);
        accessState = ACCESS_TEMPORARY_LOCK;
        SetStateTimeout(THOI_GIAN_KHOA_MS);
    } else {
        Display_Show(message, "Thu lai...");
        StartLedAlarm(THOI_GIAN_BAO_SAI_MS);
        accessState = ACCESS_WRONG_ATTEMPT;
        SetStateTimeout(THOI_GIAN_BAO_SAI_MS);
    }
}

/* ==================== XU LY THE RFID ==================== */
static void ShowCardCountMessage(const char *title, AccessState_t nextState){
    char cntStr[4];
    char line[OLED_LINE_BUFFER_SIZE];

    NumberToString(Store_CountCards(), cntStr);
    strcpy(line, "So the: ");
    strcat(line, cntStr);
    ShowTemporaryMessage(title, line, THOI_GIAN_THONG_BAO_MS, nextState);
}

static void HandleCardAccess(const uint8_t *uid){
#if CHO_PHEP_DANG_KY_THE_DAU
    if (Store_CountCards() == 0){
        uint8_t ok = (Store_AddCard(uid) == STORE_ADD_OK) && Store_Save();
        ClearPassword();
        if (ok){
            ShowTemporaryMessage("DA DANG KY THE", "THE DAU TIEN",
                                 THOI_GIAN_THONG_BAO_MS, ACCESS_IDLE);
        } else {
            ShowTemporaryMessage("LOI GHI FLASH", "",
                                 THOI_GIAN_THONG_BAO_MS, ACCESS_IDLE);
        }
        return;
    }
#endif

    if (Store_FindCard(uid) >= 0){
        OpenDoor("THE HOP LE");
    } else {
        HandleWrongAccess("THE KHONG HOP LE");
    }
}

static void AddCard(const uint8_t *uid){
    uint8_t r = Store_AddCard(uid);
    if (r == STORE_ADD_OK){
        if (Store_Save()){
            ShowCardCountMessage("DA THEM THE", ACCESS_ADMIN_MENU);
        } else {
            ShowTemporaryMessage("LOI GHI FLASH", "", THOI_GIAN_THONG_BAO_MS, ACCESS_ADMIN_MENU);
        }
    } else if (r == STORE_ADD_EXIST){
        ShowTemporaryMessage("THE DA TON TAI", "", THOI_GIAN_THONG_BAO_MS, ACCESS_ADMIN_MENU);
    } else {
        ShowTemporaryMessage("DANH SACH DAY", "", THOI_GIAN_THONG_BAO_MS, ACCESS_ADMIN_MENU);
    }
}

static void DeleteCard(const uint8_t *uid){
    if (Store_DelCard(uid)){
        if (Store_Save()){
            ShowCardCountMessage("DA XOA THE", ACCESS_IDLE);
        } else {
            ShowTemporaryMessage("LOI GHI FLASH", "", THOI_GIAN_THONG_BAO_MS, ACCESS_IDLE);
        }
    } else {
        ShowTemporaryMessage("KHONG TIM THAY", "", THOI_GIAN_THONG_BAO_MS, ACCESS_IDLE);
    }
}

/* ==================== XU LY MAT KHAU ==================== */
static uint8_t UpdatePasswordFromKey(uint8_t key){
    if (key >= '0' && key <= '9'){
        if (passwordLength < STORE_PW_MAX){
            passwordBuffer[passwordLength++] = (char)key;
            passwordBuffer[passwordLength] = '\0';
        }
        return 1;
    }

    if (key == '*'){
        if (passwordLength > 0){
            passwordLength--;
            passwordBuffer[passwordLength] = '\0';
        }
        return 1;
    }

    return 0;
}

static void CheckEnteredPassword(void){
    if (Store_CheckPw(PW_ADMIN, passwordBuffer)){
        failedAccessCount = 0;
        ClearPassword();
        ShowTemporaryMessage("ADMIN DANG NHAP", "", THOI_GIAN_ADMIN_MS, ACCESS_ADMIN_MENU);
    } else if (Store_CheckPw(PW_USER, passwordBuffer)){
        OpenDoor("MAT KHAU DUNG");
    } else {
        HandleWrongAccess("SAI MAT KHAU");
    }
}

static void SaveNewPassword(void){
    uint8_t other = (passwordAccountToChange == PW_ADMIN) ? PW_USER : PW_ADMIN;

    if (passwordLength < STORE_PW_MIN){
        ShowTemporaryMessage("TOI THIEU 4 SO", "", THOI_GIAN_LOI_MK_MS, ACCESS_CHANGE_PASSWORD_INPUT);
    } else if (Store_CheckPw(other, passwordBuffer)){
        ShowTemporaryMessage("TRUNG MK KIA", "Nhap MK khac", THOI_GIAN_LOI_MK_MS, ACCESS_CHANGE_PASSWORD_INPUT);
    } else {
        uint8_t ok;
        Store_SetPw(passwordAccountToChange, passwordBuffer);
        ok = Store_Save();
        ClearPassword();
        if (ok){
            ShowTemporaryMessage("DA DOI MAT KHAU", "", THOI_GIAN_THONG_BAO_MS, ACCESS_ADMIN_MENU);
        } else {
            ShowTemporaryMessage("LOI GHI FLASH", "", THOI_GIAN_THONG_BAO_MS, ACCESS_ADMIN_MENU);
        }
    }
}

/* ==================== MAY TRANG THAI & TIMEOUT ==================== */
static void HandleKeypadInput(uint8_t key){
    switch (accessState){
        case ACCESS_IDLE:
            if (key >= '0' && key <= '9'){
                ClearPassword();
                UpdatePasswordFromKey(key);
                accessState = ACCESS_PASSWORD_INPUT;
                ShowPasswordInput("NHAP MAT KHAU");
            }
            break;

        case ACCESS_PASSWORD_INPUT:
            if (UpdatePasswordFromKey(key)){
                if (passwordLength == 0){
                    ReturnToIdle();
                } else {
                    ShowPasswordInput("NHAP MAT KHAU");
                }
            } else if (key == '#'){
                CheckEnteredPassword();
            } else if (key == 'D'){
                ReturnToIdle();
            }
            break;

        case ACCESS_ADMIN_MENU:
            if (key == '1'){
                accessState = ACCESS_ADD_CARD;
                Display_Show4("THEM THE MOI", "Dat the len dau doc", "", "D: Quay lai");
            } else if (key == '2'){
                accessState = ACCESS_DELETE_CARD;
                Display_Show4("XOA THE", "Dat the can xoa", "len dau doc", "D: Quay lai");
            } else if (key == '3'){
                accessState = ACCESS_CHANGE_PASSWORD_SELECT;
                Display_Show4("DOI MAT KHAU", "1 Mat khau User", "2 Mat khau Admin", "D: Quay lai");
            } else if (key == 'D'){
                ReturnToIdle();
            }
            break;

        case ACCESS_ADD_CARD:
        case ACCESS_DELETE_CARD:
            if (key == 'D'){
                accessState = ACCESS_ADMIN_MENU;
                ShowAdminMenu();
            }
            break;

        case ACCESS_CHANGE_PASSWORD_SELECT:
            if (key == '1' || key == '2'){
                passwordAccountToChange = (key == '1') ? PW_USER : PW_ADMIN;
                ClearPassword();
                accessState = ACCESS_CHANGE_PASSWORD_INPUT;
                ShowNewPasswordScreen();
            } else if (key == 'D'){
                accessState = ACCESS_ADMIN_MENU;
                ShowAdminMenu();
            }
            break;

        case ACCESS_CHANGE_PASSWORD_INPUT:
            if (UpdatePasswordFromKey(key)){
                ShowNewPasswordScreen();
            } else if (key == '#'){
                SaveNewPassword();
            } else if (key == 'D'){
                ClearPassword();
                accessState = ACCESS_ADMIN_MENU;
                ShowAdminMenu();
            }
            break;

        default:
            accessState = ACCESS_IDLE;
            break;
    }
}

static void HandleInputEvent(const Event_t *ev){
    if (IsSystemBusy(accessState)){
        return;
    }

    if (ev->source == INPUT_SOURCE_RFID){
        if (accessState == ACCESS_IDLE || accessState == ACCESS_PASSWORD_INPUT){
            HandleCardAccess(ev->cardUid);
        } else if (accessState == ACCESS_ADD_CARD){
            AddCard(ev->cardUid);
        } else if (accessState == ACCESS_DELETE_CARD){
            DeleteCard(ev->cardUid);
        }
    } else {
        HandleKeypadInput(ev->keyValue);
    }

    RefreshStateTimeout();
}

static void HandleStateTimeout(void){
    switch (accessState){
        case ACCESS_STARTUP:
            if (rfidReaderReady){
                ShowTemporaryMessage("RC522: OK", "", THOI_GIAN_KHOI_DONG_MS, ACCESS_IDLE);
            } else {
                ShowTemporaryMessage("RC522: LOI NOI", "Kiem tra day SPI", THOI_GIAN_KHOI_DONG_MS, ACCESS_IDLE);
            }
            break;

        case ACCESS_SHOW_MESSAGE:
            ClearPendingInputEvents();
            EnterNextState(stateAfterMessage);
            break;

        case ACCESS_DOOR_OPEN:
            Servo_Write(SERVO_GOC_DONG);
            Display_Show("DONG CUA...", "");
            accessState = ACCESS_DOOR_CLOSING;
            SetStateTimeout(THOI_GIAN_DONG_MS);
            break;

        case ACCESS_TEMPORARY_LOCK:
            failedAccessCount = 0;
            ClearPendingInputEvents();
            ReturnToIdle();
            break;

        default:
            ClearPendingInputEvents();
            ReturnToIdle();
            break;
    }
}

/* ==================== CAC TASK FREERTOS ==================== */
static void Task_Keypad(void *pvParameters){
    Event_t ev;
    uint8_t settle = KEYPAD_SETTLE_LOOPS;
    (void)pvParameters;

    memset(&ev, 0, sizeof(ev));
    ev.source = INPUT_SOURCE_KEYPAD;

    for(;;){
        char k = Keypad_GetKey();
        if (settle > 0){
            settle--;
        } else if (k != '\0'){
            ev.keyValue = (uint8_t)k;
            /* Đưa dữ liệu vào queue trước khi set bit đánh thức để không mất sự kiện. */
            if (xQueueSend(xQueue, &ev, 0) == pdPASS){
                xEventGroupSetBits(xEventGroup, EVT_BIT_KEYPAD);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(KEYPAD_LOOP_MS));
    }
}

static void Task_RFID(void *pvParameters){
    Event_t ev;
    uint8_t uid[4];
    uint8_t ver;
    uint8_t retry = 0;
    uint8_t cool = 0;
    uint8_t chk = 0;
    (void)pvParameters;

    memset(&ev, 0, sizeof(ev));
    ev.source = INPUT_SOURCE_RFID;

    for(;;){
        if (!rfidReaderReady){
            if (retry > 0){
                retry--;
            } else {
                RC522_Init();
                ver = RC522_ReadReg(RC522_REG_VERSION_ADDR);
                if (ver != 0x00 && ver != 0xFF){
                    rfidReaderReady = 1;
                    cool = 0;
                    chk = 0;
                } else {
                    retry = RC522_RETRY_LOOPS;
                }
            }
        } else {
            if (cool > 0){
                cool--;
            } else if (RC522_Request() == RC522_OK && RC522_Anticoll(uid) == RC522_OK){
                RC522_Halt();
                memcpy(ev.cardUid, uid, 4);
                if (xQueueSend(xQueue, &ev, 0) == pdPASS){
                    xEventGroupSetBits(xEventGroup, EVT_BIT_RFID);
                }
                cool = RFID_COOLDOWN_LOOPS;
            }

            /* Kiểm tra SPI định kỳ để phát hiện và khôi phục kết nối RC522. */
            chk++;
            if (chk >= RC522_CHECK_LOOPS){
                chk = 0;
                ver = RC522_ReadReg(RC522_REG_VERSION_ADDR);
                if (ver == 0x00 || ver == 0xFF){
                    rfidReaderReady = 0;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(RFID_LOOP_MS));
    }
}

static void Task_Access(void *pvParameters){
    Event_t ev;
    (void)pvParameters;

    ClearPassword();
    failedAccessCount = 0;
    StartLedAlarm(300);
    Display_Show("KHOI DONG...", "");
    accessState = ACCESS_STARTUP;
    SetStateTimeout(THOI_GIAN_KHOI_DONG_MS);

    for(;;){
        /* Task ngủ đến khi có sự kiện hoặc hết hạn trạng thái hiện tại. */
        TickType_t waitTicks = (accessState == ACCESS_IDLE) ? portMAX_DELAY : GetRemainingTicks(stateDeadline);
        EventBits_t bits = xEventGroupWaitBits(xEventGroup,
                                               EVT_BIT_ALL_INPUT,
                                               pdTRUE,
                                               pdFALSE,
                                               waitTicks);

        if ((bits & EVT_BIT_ALL_INPUT) != 0){
            while (xQueueReceive(xQueue, &ev, 0) == pdPASS){
                HandleInputEvent(&ev);
            }
        }

        if (accessState != ACCESS_IDLE && GetRemainingTicks(stateDeadline) == 0){
            HandleStateTimeout();
        }
    }
}

static void Task_Display(void *pvParameters){
    DisplayMessage_t msg;
    uint8_t oledWait = OLED_POWERUP_LOOPS;
    uint8_t oledReady = 0;
    uint8_t ledDiv = 0;
    (void)pvParameters;

    for(;;){
        if (!oledReady){
            if (oledWait > 0){
                oledWait--;
            } else {
                OLED_Init();
                oledReady = 1;
            }
        } else if (xQueueReceive(xDisplayQueue, &msg, 0) == pdPASS){
            /* Bỏ bản tin cũ, chỉ cập nhật OLED bằng trạng thái mới nhất. */
            while (xQueueReceive(xDisplayQueue, &msg, 0) == pdPASS){}
            OLED_PrintCenter(0, msg.title);
            OLED_PrintCenter(2, msg.text1);
            OLED_PrintCenter(4, msg.text2);
            OLED_PrintCenter(6, msg.hint);
        }

        ledDiv++;
        if (ledDiv >= LED_PERIOD_LOOPS){
            ledDiv = 0;
            if (alarmTimeRemainingMs > 0){
                Led_Toggle();
                if (alarmTimeRemainingMs > 100){
                    alarmTimeRemainingMs -= 100;
                } else {
                    alarmTimeRemainingMs = 0;
                    Led_Off();
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(DISPLAY_LOOP_MS));
    }
}

/* ==================== MAIN & HOOKS ==================== */
int main(void){
    Keypad_Init();
    Led_Init();
    Servo_Init();
    Servo_Write(SERVO_GOC_DONG);
    Store_Load();

    xQueue        = xQueueCreate(8, sizeof(Event_t));
    xDisplayQueue = xQueueCreate(4, sizeof(DisplayMessage_t));
    xEventGroup   = xEventGroupCreate();

    if (xQueue == NULL || xDisplayQueue == NULL || xEventGroup == NULL){
        Led_On();
        for(;;){}
    }

    xTaskCreate(Task_Access,  "access",  320, NULL, 3, NULL);
    xTaskCreate(Task_Keypad,  "keypad",  192, NULL, 2, NULL);
    xTaskCreate(Task_RFID,    "rfid",    256, NULL, 2, NULL);
    xTaskCreate(Task_Display, "display", 256, NULL, 1, NULL);

    vTaskStartScheduler();
    for(;;){}
}

/* Dừng hệ thống khi cấp phát thất bại hoặc task bị tràn stack. */
void vApplicationMallocFailedHook(void){
    taskDISABLE_INTERRUPTS();
    for(;;){}
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *taskName){
    (void)task;
    (void)taskName;
    taskDISABLE_INTERRUPTS();
    for(;;){}
}
