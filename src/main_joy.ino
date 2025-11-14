#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <EEPROM.h>

// Пины джойстиков (настрой под свою схему)
#define LEFT_JOYSTICK_X    A0
#define LEFT_JOYSTICK_Y    A1
#define RIGHT_JOYSTICK_X   A2
#define RIGHT_JOYSTICK_Y   A3
#define LED_PIN            8  // Светодиод на пине 8 для индикации передачи

// MAVLink константы
#define MAVLINK_MSG_ID_MANUAL_CONTROL 69
#define MAV_COMP_ID_PARACHUTE 161
#define MAVLINK_MAX_PACKET_LEN 263

// EEPROM адреса для хранения калибровки
#define EEPROM_SIZE 512
#define EEPROM_CALIBRATION_FLAG 0
#define EEPROM_LEFT_X_MIN 4
#define EEPROM_LEFT_X_MAX 8
#define EEPROM_LEFT_Y_MIN 12
#define EEPROM_LEFT_Y_MAX 16
#define EEPROM_RIGHT_X_MIN 20
#define EEPROM_RIGHT_X_MAX 24
#define EEPROM_RIGHT_Y_MIN 28
#define EEPROM_RIGHT_Y_MAX 32

// MAC адрес приемника (замени на свой)
uint8_t receiverMac[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// Глобальные переменные
const int scale = 1000;
bool calibrating = false;
unsigned long calibrationStartTime = 0;
unsigned long lastBlinkTime = 0;
bool ledState = false;

// Структура для хранения калибровочных значений
struct CalibrationData {
    int leftXMin, leftXMax, leftYMin, leftYMax;
    int rightXMin, rightXMax, rightYMin, rightYMax;
} calData;

// Структура MAVLink сообщения
typedef struct __attribute__((packed)) {
    uint8_t magic;
    uint8_t len;
    uint8_t incompat_flags;
    uint8_t compat_flags;
    uint8_t seq;
    uint8_t sysid;
    uint8_t compid;
    uint8_t msgid;
    uint8_t payload[255];
    uint16_t checksum;
} mavlink_message_t;

// Структура manual_control payload
typedef struct __attribute__((packed)) {
    int16_t x, y, z, r;
    uint16_t buttons;
    uint8_t target;
    uint16_t buttons2;
    uint16_t enabled_extensions;
    uint16_t s, t;
    int16_t aux1, aux2, aux3, aux4, aux5, aux6, aux7, aux8, aux9, aux10;
} manual_control_payload_t;

// Callback отправки данных
void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
    if (status == ESP_NOW_SEND_SUCCESS) {
        //Serial.print("✓");
        // Мигаем светодиодом при успешной отправке
        digitalWrite(LED_PIN, LOW);
        lastBlinkTime = millis();
    } else {
        Serial.print("✗");
    }
}

// Управление светодиодом
void updateLED() {
    if (calibrating) {
        // Быстрое мигание при калибровке
        if (millis() - lastBlinkTime > 200) {
            ledState = !ledState;
            digitalWrite(LED_PIN, ledState);
            lastBlinkTime = millis();
        }
    } else {
        // Гасим светодиод через 100ms после отправки
        if (millis() - lastBlinkTime > 100) {
            digitalWrite(LED_PIN, HIGH);
        }
    }
}

// Инициализация пинов
void setupPins() {
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);
    analogReadResolution(12);
}

// Сохранение калибровки в EEPROM
void saveCalibration() {
    EEPROM.put(EEPROM_CALIBRATION_FLAG, 0xAB); // Флаг что калибровка есть
    EEPROM.put(EEPROM_LEFT_X_MIN, calData.leftXMin);
    EEPROM.put(EEPROM_LEFT_X_MAX, calData.leftXMax);
    EEPROM.put(EEPROM_LEFT_Y_MIN, calData.leftYMin);
    EEPROM.put(EEPROM_LEFT_Y_MAX, calData.leftYMax);
    EEPROM.put(EEPROM_RIGHT_X_MIN, calData.rightXMin);
    EEPROM.put(EEPROM_RIGHT_X_MAX, calData.rightXMax);
    EEPROM.put(EEPROM_RIGHT_Y_MIN, calData.rightYMin);
    EEPROM.put(EEPROM_RIGHT_Y_MAX, calData.rightYMax);
    
    if (EEPROM.commit()) {
        Serial.println("✓ Калибровка сохранена в EEPROM");
    } else {
        Serial.println("✗ Ошибка сохранения в EEPROM");
    }
}

// Загрузка калибровки из EEPROM
bool loadCalibration() {
    uint8_t flag;
    EEPROM.get(EEPROM_CALIBRATION_FLAG, flag);
    
    if (flag != 0xAB) {
        Serial.println("Калибровка не найдена в EEPROM");
        return false;
    }
    
    EEPROM.get(EEPROM_LEFT_X_MIN, calData.leftXMin);
    EEPROM.get(EEPROM_LEFT_X_MAX, calData.leftXMax);
    EEPROM.get(EEPROM_LEFT_Y_MIN, calData.leftYMin);
    EEPROM.get(EEPROM_LEFT_Y_MAX, calData.leftYMax);
    EEPROM.get(EEPROM_RIGHT_X_MIN, calData.rightXMin);
    EEPROM.get(EEPROM_RIGHT_X_MAX, calData.rightXMax);
    EEPROM.get(EEPROM_RIGHT_Y_MIN, calData.rightYMin);
    EEPROM.get(EEPROM_RIGHT_Y_MAX, calData.rightYMax);
    
    Serial.println("✓ Калибровка загружена из EEPROM");
    printCalibration();
    return true;
}

// Печать текущей калибровки
void printCalibration() {
    Serial.println("Текущая калибровка:");
    Serial.printf("  Left X:  %4d - %4d\n", calData.leftXMin, calData.leftXMax);
    Serial.printf("  Left Y:  %4d - %4d\n", calData.leftYMin, calData.leftYMax);
    Serial.printf("  Right X: %4d - %4d\n", calData.rightXMin, calData.rightXMax);
    Serial.printf("  Right Y: %4d - %4d\n", calData.rightYMin, calData.rightYMax);
}

// Автоматическая калибровка по умолчанию
void setDefaultCalibration() {
    calData.leftXMin = 0; calData.leftXMax = 4095;
    calData.leftYMin = 0; calData.leftYMax = 4095;
    calData.rightXMin = 0; calData.rightXMax = 4095;
    calData.rightYMin = 0; calData.rightYMax = 4095;
    Serial.println("Установлена калибровка по умолчанию");
}

// Функция калибровки джойстиков
void calibrateJoysticks() {
    calibrating = true;
    calibrationStartTime = millis();
    
    Serial.println("\n=== КАЛИБРОВКА ДЖОЙСТИКОВ ===");
    Serial.println("1. Отпустите все джойстики в нейтральное положение");
    Serial.println("2. Через 3 секунды начните двигать джойстики");
    Serial.println("3. Двигайте каждый джойстик по всем направлениям");
    Serial.println("4. Калибровка автоматически завершится через 10 секунд");
    Serial.println("5. Светодиод быстро мигает во время калибровки");
    Serial.println("============================\n");
    
    // Сброс минимальных/максимальных значений
    calData.leftXMin = 4095; calData.leftXMax = 0;
    calData.leftYMin = 4095; calData.leftYMax = 0;
    calData.rightXMin = 4095; calData.rightXMax = 0;
    calData.rightYMin = 4095; calData.rightYMax = 0;
    
    delay(3000); // Пауза перед началом калибровки
    Serial.println("Начинаем калибровку... Двигайте джойстики!");
}

// Обновление калибровки в реальном времени
void updateCalibration() {
    if (!calibrating) return;
    
    // Чтение текущих значений
    int leftX = analogRead(LEFT_JOYSTICK_X);
    int leftY = analogRead(LEFT_JOYSTICK_Y);
    int rightX = analogRead(RIGHT_JOYSTICK_X);
    int rightY = analogRead(RIGHT_JOYSTICK_Y);
    
    // Обновление минимальных/максимальных значений
    calData.leftXMin = min(calData.leftXMin, leftX);
    calData.leftXMax = max(calData.leftXMax, leftX);
    calData.leftYMin = min(calData.leftYMin, leftY);
    calData.leftYMax = max(calData.leftYMax, leftY);
    calData.rightXMin = min(calData.rightXMin, rightX);
    calData.rightXMax = max(calData.rightXMax, rightX);
    calData.rightYMin = min(calData.rightYMin, rightY);
    calData.rightYMax = max(calData.rightYMax, rightY);
    
    // Проверка времени калибровки (10 секунд)
    if (millis() - calibrationStartTime > 10000) {
        calibrating = false;
        saveCalibration();
        Serial.println("\n✓ Калибровка завершена!");
        printCalibration();
        // Гасим светодиод после калибровки
        digitalWrite(LED_PIN, LOW);
    }
}

// Чтение и нормализация значения джойстика
float readJoystickValue(int pin, int minVal, int maxVal) {
    int raw = analogRead(pin);
    raw = constrain(raw, minVal, maxVal);
    float value = map(raw, minVal, maxVal, -1000, 1000) / 1000.0;
    return value;
}

// Расчет CRC для MAVLink
uint16_t crc_calculate(const uint8_t *p, int count) {
    uint16_t crc = 0xffff;
    while (count--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) {
            if (crc & 1) {
                crc = (crc >> 1) ^ 0x8408;
            } else {
                crc = (crc >> 1);
            }
        }
    }
    return crc;
}

// Создание MAVLink manual_control сообщения
void createMavlinkManualControl(float left_x, float left_y, float right_x, float right_y, mavlink_message_t* msg) {
    manual_control_payload_t payload;
    
    payload.x = (int16_t)(scale * right_y);
    payload.y = (int16_t)(scale * right_x);
    payload.z = (int16_t)(scale * left_y);
    payload.r = (int16_t)(scale * left_x);
    
    payload.buttons = 0;
    payload.target = 1;
    payload.buttons2 = 0;
    payload.enabled_extensions = 0;
    payload.s = 0; payload.t = 0;
    payload.aux1 = 0; payload.aux2 = 0; payload.aux3 = 0; payload.aux4 = 0;
    payload.aux5 = 0; payload.aux6 = 0; payload.aux7 = 0; payload.aux8 = 0;
    payload.aux9 = 0; payload.aux10 = 0;

    msg->magic = 0xFD;
    msg->len = sizeof(manual_control_payload_t);
    msg->incompat_flags = 0;
    msg->compat_flags = 0;
    static uint8_t seq = 0;
    msg->seq = seq++;
    msg->sysid = 127;
    msg->compid = MAV_COMP_ID_PARACHUTE;
    msg->msgid = MAVLINK_MSG_ID_MANUAL_CONTROL;
    
    memcpy(msg->payload, &payload, sizeof(payload));
    
    uint8_t crc_extra = 147;
    uint8_t checksum_data[sizeof(manual_control_payload_t) + 1];
    memcpy(checksum_data, &payload, sizeof(payload));
    checksum_data[sizeof(manual_control_payload_t)] = crc_extra;
    
    msg->checksum = crc_calculate(checksum_data, sizeof(checksum_data));
}

// Инициализация ESP-NOW
void setupESPNow() {
    WiFi.mode(WIFI_STA);
    
    if (esp_now_init() != ESP_OK) {
        Serial.println("Ошибка инициализации ESP-NOW");
        return;
    }
    
    esp_now_register_send_cb(OnDataSent);
    
    esp_now_peer_info_t peerInfo;
    memset(&peerInfo, 0, sizeof(peerInfo));
    memcpy(peerInfo.peer_addr, receiverMac, 6);
    peerInfo.channel = 0;  
    peerInfo.encrypt = false;
    
    if (esp_now_add_peer(&peerInfo) != ESP_OK) {
        Serial.println("Ошибка добавления пира");
        return;
    }
    
    Serial.println("ESP-NOW инициализирован");
}

// Отправка MAVLink manual_control пакета
void sendMavlinkManualControl(float left_x, float left_y, float right_x, float right_y) {
    mavlink_message_t message;
    createMavlinkManualControl(left_x, left_y, right_x, right_y, &message);
    
    uint8_t buffer[MAVLINK_MAX_PACKET_LEN];
    uint16_t len = 0;
    
    memcpy(buffer + len, &message.magic, 1); len += 1;
    memcpy(buffer + len, &message.len, 1); len += 1;
    memcpy(buffer + len, &message.incompat_flags, 1); len += 1;
    memcpy(buffer + len, &message.compat_flags, 1); len += 1;
    memcpy(buffer + len, &message.seq, 1); len += 1;
    memcpy(buffer + len, &message.sysid, 1); len += 1;
    memcpy(buffer + len, &message.compid, 1); len += 1;
    memcpy(buffer + len, &message.msgid, 1); len += 1;
    memcpy(buffer + len, message.payload, message.len); len += message.len;
    memcpy(buffer + len, &message.checksum, 2); len += 2;
    
    esp_now_send(receiverMac, buffer, len);
}

// Обработка команд из Serial
void handleSerialCommands() {
    if (Serial.available()) {
        String command = Serial.readStringUntil('\n');
        command.trim();
        
        if (command == "calibrate" || command == "cal") {
            calibrateJoysticks();
        } else if (command == "print" || command == "p") {
            printCalibration();
        } else if (command == "default" || command == "def") {
            setDefaultCalibration();
            saveCalibration();
        } else if (command == "help" || command == "h") {
            printHelp();
        } else if (command == "status" || command == "s") {
            printStatus();
        } else if (command == "ledtest") {
            ledTest();
        } else {
            Serial.println("Неизвестная команда. Введите 'help' для списка команд.");
        }
    }
}

// Тест светодиода
void ledTest() {
    Serial.println("Тест светодиода...");
    for (int i = 0; i < 5; i++) {
        digitalWrite(LED_PIN, HIGH);
        delay(200);
        digitalWrite(LED_PIN, LOW);
        delay(200);
    }
    Serial.println("Тест завершен");
}

// Печать справки
void printHelp() {
    Serial.println("\n=== КОМАНДЫ КАЛИБРОВКИ ===");
    Serial.println("calibrate - начать калибровку джойстиков");
    Serial.println("print     - показать текущую калибровку");
    Serial.println("default   - установить калибровку по умолчанию");
    Serial.println("status    - показать статус и значения джойстиков");
    Serial.println("ledtest   - протестировать светодиод");
    Serial.println("help      - показать эту справку");
    Serial.println("==========================\n");
}

// Печать статуса
void printStatus() {
    int leftX = analogRead(LEFT_JOYSTICK_X);
    int leftY = analogRead(LEFT_JOYSTICK_Y);
    int rightX = analogRead(RIGHT_JOYSTICK_X);
    int rightY = analogRead(RIGHT_JOYSTICK_Y);
    
    Serial.println("\n=== СТАТУС ДЖОЙСТИКОВ ===");
    Serial.printf("Left:  X=%4d (%.2f) Y=%4d (%.2f)\n", 
                  leftX, readJoystickValue(LEFT_JOYSTICK_X, calData.leftXMin, calData.leftXMax),
                  leftY, readJoystickValue(LEFT_JOYSTICK_Y, calData.leftYMin, calData.leftYMax));
    Serial.printf("Right: X=%4d (%.2f) Y=%4d (%.2f)\n",
                  rightX, readJoystickValue(RIGHT_JOYSTICK_X, calData.rightXMin, calData.rightXMax),
                  rightY, readJoystickValue(RIGHT_JOYSTICK_Y, calData.rightYMin, calData.rightYMax));
    Serial.println("LED:   мигает при отправке данных");
    Serial.println("========================\n");
}

void setup() {
    Serial.begin(115200);
    
    // Инициализация EEPROM
    EEPROM.begin(EEPROM_SIZE);
    
    setupPins();
    
    // Тест светодиода при запуске
    ledTest();
    
    // Загрузка калибровки или установка по умолчанию
    if (!loadCalibration()) {
        setDefaultCalibration();
        saveCalibration();
    }
    
    setupESPNow();
    
    Serial.println("\n=== MAVLINK ДЖОЙСТИК КОНТРОЛЛЕР ===");
    Serial.println("Готов к работе! Команды через Serial:");
    Serial.println("  - Введите 'help' для списка команд");
    Serial.println("  - Светодиод на пине 2 мигает при отправке");
    printCalibration();
}

void loop() {
    // Обновление калибровки если она активна
    if (calibrating) {
        updateCalibration();
    } else {
        // Нормальная работа - чтение и отправка данных
        float leftX = readJoystickValue(LEFT_JOYSTICK_X, calData.leftXMin, calData.leftXMax);
        float leftY = readJoystickValue(LEFT_JOYSTICK_Y, calData.leftYMin, calData.leftYMax);
        float rightX = readJoystickValue(RIGHT_JOYSTICK_X, calData.rightXMin, calData.rightXMax);
        float rightY = readJoystickValue(RIGHT_JOYSTICK_Y, calData.rightYMin, calData.rightYMax);
        
        sendMavlinkManualControl(leftX, leftY, rightX, rightY);
    }
    
    // Обновление светодиода
    updateLED();
    
    // Обработка Serial команд
    handleSerialCommands();
    
    delay(50); // 20 Гц
}
