## esp32-c3 super mini
```
======  receiver.ino  ====
#include <esp_now.h>
#include <WiFi.h>

// Структура MAVLink manual_control (должна совпадать с передатчиком)
typedef struct __attribute__((packed)) {
    int16_t x;        // pitch: -1000 до +1000
    int16_t y;        // roll: -1000 до +1000
    int16_t z;        // thrust: -1000 до +1000  
    int16_t r;        // yaw: -1000 до +1000
    uint16_t buttons;
    uint8_t target;
    uint16_t buttons2;
    uint16_t enabled_extensions;
    uint16_t s, t;
    int16_t aux1, aux2, aux3, aux4, aux5, aux6, aux7, aux8, aux9, aux10;
} mavlink_manual_control_t;

// Управляющие переменные (для интеграции с твоим кодом)
float controlRoll = 0, controlPitch = 0, controlThrottle = 0, controlYaw = 0;
bool newData = false;

// Callback приема данных
void OnDataRecv(const uint8_t * mac, const uint8_t *incomingData, int len) {
    if (len == sizeof(mavlink_manual_control_t)) {
        mavlink_manual_control_t *data = (mavlink_manual_control_t *)incomingData;
        
        // Конвертация из MAVLink формата (-1000..+1000) в нормализованный (-1.0..+1.0)
        controlPitch = data->x / 1000.0f;    // pitch: правый Y
        controlRoll = data->y / 1000.0f;     // roll: правый X
        controlThrottle = data->z / 1000.0f; // thrust: левый Y
        controlYaw = data->r / 1000.0f;      // yaw: левый X
        
        // Нормализация throttle от -1..1 к 0..1 (если нужно для твоего кода)
        // controlThrottle = (controlThrottle + 1.0f) / 2.0f;
        
        newData = true;
        
        Serial.printf("MAVLink: P:%.2f R:%.2f T:%.2f Y:%.2f\n",
                     controlPitch, controlRoll, controlThrottle, controlYaw);
    }
}

void setup() {
    Serial.begin(115200);
    WiFi.mode(WIFI_STA);
    
    if (esp_now_init() != ESP_OK) {
        Serial.println("ESP-NOW init failed");
        return;
    }
    
    esp_now_register_recv_cb(OnDataRecv);
    Serial.println("MAVLink Receiver ready");
}

void loop() {
    if (newData) {
        // Здесь интегрируй с твоим кодом управления дроном
        // Используй переменные:
        // - controlPitch, controlRoll, controlThrottle, controlYaw
        
        // Пример интеграции:
        // controlRoll = controlRoll;
        // controlPitch = controlPitch; 
        // controlYaw = controlYaw;
        // controlThrottle = controlThrottle;
        
        newData = false;
    }
    
    delay(10);
}

=== rc.cpp  ====

bool readRC() {
    // Используем данные ESP-NOW
    if (newData) {
        controlRoll = controlRoll;
        controlPitch = controlPitch;
        controlYaw = controlYaw;
        controlThrottle = controlThrottle;
        controlMode = 0; // или установи нужный режим
        
        controlTime = t;
        newData = false;
        return true;
    }
    
    // Fallback на SBUS если нужно
    // if (rc.read()) { ... }
    
    return false;
}
```
