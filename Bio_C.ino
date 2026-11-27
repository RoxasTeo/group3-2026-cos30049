#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <DHT.h>
#include <math.h>

// ==========================================
// WIFI AND API CONFIGURATION
// ==========================================

const char* WIFI_SSID = "WIFI_NAME";
const char* WIFI_PASSWORD = "WIFI_PASSWORD";

const char* API_BASE_URL = "http://COMPUTER_IP:8080";
const char* DEVICE_API_KEY = "API_KEY_IN_ENV";

// Registered device identifier.
const char* DEVICE_CODE = "DEVICE_CODE";


// ==========================================
// SENSOR PIN CONFIGURATION
// ==========================================

// DHT11
#define DHT_PIN 4
#define DHT_TYPE DHT11

// Ultrasonic sensor HC-SR04
#define TRIG_PIN 5
#define ECHO_PIN 18

// Soil moisture sensor
#define SOIL_MOISTURE_PIN 34

DHT dht(DHT_PIN, DHT_TYPE);


// ==========================================
// SOIL MOISTURE CALIBRATION
// ==========================================

// Replace these example values with your actual
// dry-soil and wet-soil ADC readings.

const int SOIL_DRY_VALUE = 3000;
const int SOIL_WET_VALUE = 1200;


// ==========================================
// MOVEMENT DETECTION CONFIGURATION
// ==========================================

const float MOVEMENT_THRESHOLD_CM = 10.0;

const int CONFIRMATION_COUNT = 3;

const unsigned long MOVEMENT_INTERVAL = 200;
const unsigned long SENSOR_INTERVAL = 60000;


// ==========================================
// GLOBAL VARIABLES
// ==========================================

float baselineDistance = -1;
float latestDistance = -1;

int movementCount = 0;

bool intrusionDetected = false;

unsigned long lastMovementCheck = 0;
unsigned long lastSensorReading = 0;


// ==========================================
// CONNECT TO WIFI
// ==========================================

void connectWiFi() {

    Serial.println();
    Serial.print("Connecting to WiFi");

    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    while (WiFi.status() != WL_CONNECTED) {

        delay(500);
        Serial.print(".");
    }

    Serial.println();
    Serial.println("WiFi connected!");

    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
}


// ==========================================
// SEND JSON TO PHP API
// ==========================================

bool postJson(const char* endpoint, const String& jsonData) {

    if (WiFi.status() != WL_CONNECTED) {

        Serial.println("WiFi disconnected. Reconnecting...");

        connectWiFi();
    }

    HTTPClient http;

    String url = String(API_BASE_URL) + endpoint;

    http.begin(url);

    http.addHeader("Content-Type", "application/json");

    http.addHeader("X-Device-Key", DEVICE_API_KEY);

    Serial.println();
    Serial.println("Sending data:");
    Serial.println(jsonData);

    int httpResponseCode = http.POST(jsonData);

    Serial.print("HTTP Response Code: ");
    Serial.println(httpResponseCode);

    String response = http.getString();

    if (response.length() > 0) {

        Serial.println(response);
    }

    http.end();

    if (httpResponseCode >= 200 && httpResponseCode < 300) {

        return true;
    }

    Serial.println("Failed to upload data.");

    return false;
}


// ==========================================
// READ ULTRASONIC DISTANCE
// ==========================================

float readDistanceCM() {

    const int SAMPLE_COUNT = 3;

    float readings[SAMPLE_COUNT];

    int validCount = 0;

    for (int i = 0; i < SAMPLE_COUNT; i++) {

        digitalWrite(TRIG_PIN, LOW);
        delayMicroseconds(2);

        digitalWrite(TRIG_PIN, HIGH);
        delayMicroseconds(10);

        digitalWrite(TRIG_PIN, LOW);

        long duration = pulseIn(
            ECHO_PIN,
            HIGH,
            30000
        );

        if (duration > 0) {

            float distance = duration * 0.0343 / 2.0;

            if (distance > 2 && distance < 400) {

                readings[validCount] = distance;

                validCount++;
            }
        }

        delay(10);
    }

    // Require at least two valid readings.

    if (validCount < 2) {

        return -1;
    }

    // Sort readings to obtain the median.

    for (int i = 0; i < validCount - 1; i++) {

        for (int j = i + 1; j < validCount; j++) {

            if (readings[i] > readings[j]) {

                float temp = readings[i];

                readings[i] = readings[j];

                readings[j] = temp;
            }
        }
    }

    return readings[validCount / 2];
}


// ==========================================
// SEND MOVEMENT ALERT
// ==========================================

void sendMovementAlert(
    float baseline,
    float current
) {

    JsonDocument doc;

    // Identify the ESP32 device.
    // PHP resolves its active tracking assignment.

    doc["device_code"] = DEVICE_CODE;

    doc["alert_type"] = "movement_detected";

    doc["message"] =
        "Possible intrusion detected. Baseline distance: " +
        String(baseline, 2) +
        " cm, Current distance: " +
        String(current, 2) +
        " cm.";

    // GPS coordinates are currently unavailable.

    doc["latitude"] = nullptr;
    doc["longitude"] = nullptr;

    String jsonData;

    serializeJson(doc, jsonData);

    postJson(
        "/api/add_threat_alert.php",
        jsonData
    );
}


// ==========================================
// CHECK FOR MOVEMENT / INTRUSION
// ==========================================

void checkMovement() {

    float currentDistance = readDistanceCM();

    if (currentDistance < 0) {

        return;
    }

    latestDistance = currentDistance;


    // ======================================
    // INITIAL BASELINE
    // ======================================

    if (baselineDistance < 0) {

        baselineDistance = currentDistance;

        Serial.println();
        Serial.println("Baseline established.");

        Serial.print("Baseline distance: ");

        Serial.print(baselineDistance);

        Serial.println(" cm");

        return;
    }


    // ======================================
    // CALCULATE DISTANCE CHANGE
    // ======================================

    float difference = fabs(
        currentDistance - baselineDistance
    );

    if (difference >= MOVEMENT_THRESHOLD_CM) {

        movementCount++;

        Serial.println();
        Serial.println("Possible movement detected.");

        Serial.print("Baseline distance: ");

        Serial.print(baselineDistance);

        Serial.println(" cm");

        Serial.print("Current distance: ");

        Serial.print(currentDistance);

        Serial.println(" cm");

        Serial.print("Confirmation count: ");

        Serial.println(movementCount);


        // ==================================
        // CONFIRM INTRUSION
        // ==================================

        if (
            movementCount >= CONFIRMATION_COUNT &&
            !intrusionDetected
        ) {

            intrusionDetected = true;

            Serial.println();
            Serial.println("THREAT DETECTED!");

            Serial.print("Baseline distance: ");

            Serial.print(baselineDistance);

            Serial.println(" cm");

            Serial.print("Current distance: ");

            Serial.print(currentDistance);

            Serial.println(" cm");

            sendMovementAlert(
                baselineDistance,
                currentDistance
            );
        }

    } else {

        movementCount = 0;


        // ==================================
        // INTRUSION CLEARED
        // ==================================

        if (intrusionDetected) {

            intrusionDetected = false;

            Serial.println();
            Serial.println("Intrusion cleared.");

            // Establish a new baseline.

            baselineDistance = currentDistance;
        }
    }
}


// ==========================================
// RECORD SENSOR READINGS
// ==========================================

void recordSensorReadings() {

    float temperature = dht.readTemperature();

    float humidity = dht.readHumidity();


    // ======================================
    // VALIDATE DHT11 READINGS
    // ======================================

    if (
        isnan(temperature) ||
        isnan(humidity)
    ) {

        Serial.println("Failed to read DHT11 sensor.");

        return;
    }


    // ======================================
    // READ SOIL MOISTURE
    // ======================================

    int soilMoistureRaw = analogRead(
        SOIL_MOISTURE_PIN
    );

    int soilMoisturePercent = map(
        soilMoistureRaw,
        SOIL_DRY_VALUE,
        SOIL_WET_VALUE,
        0,
        100
    );

    soilMoisturePercent = constrain(
        soilMoisturePercent,
        0,
        100
    );


    // ======================================
    // DISPLAY SENSOR READINGS
    // ======================================

    Serial.println();

    Serial.println("===== SENSOR READINGS =====");

    Serial.print("Device Code: ");

    Serial.println(DEVICE_CODE);

    Serial.print("Temperature: ");

    Serial.print(temperature);

    Serial.println(" °C");

    Serial.print("Humidity: ");

    Serial.print(humidity);

    Serial.println(" %");

    Serial.print("Soil Moisture Raw: ");

    Serial.println(soilMoistureRaw);

    Serial.print("Soil Moisture: ");

    Serial.print(soilMoisturePercent);

    Serial.println(" %");


    // ======================================
    // CREATE JSON PAYLOAD
    // ======================================

    JsonDocument doc;

    // Identify the ESP32 device.
    // PHP resolves the active tracking assignment.

    doc["device_code"] = DEVICE_CODE;

    doc["temperature"] = temperature;

    doc["humidity"] = humidity;

    doc["soil_moisture_raw"] = soilMoistureRaw;

    doc["soil_moisture_raw_percent"] =
        soilMoisturePercent;


    // GPS coordinates are currently unavailable.

    doc["latitude"] = nullptr;

    doc["longitude"] = nullptr;


    // ======================================
    // SERIALIZE JSON
    // ======================================

    String jsonData;

    serializeJson(doc, jsonData);


    // ======================================
    // UPLOAD SENSOR READINGS
    // ======================================

    postJson(
        "/api/add_sensor_reading.php",
        jsonData
    );

    Serial.println("===========================");
}


// ==========================================
// SETUP
// ==========================================

void setup() {

    Serial.begin(115200);


    // ======================================
    // SENSOR INITIALIZATION
    // ======================================

    dht.begin();

    pinMode(TRIG_PIN, OUTPUT);

    pinMode(ECHO_PIN, INPUT);

    pinMode(SOIL_MOISTURE_PIN, INPUT);

    analogReadResolution(12);


    // Initialize ultrasonic trigger.

    digitalWrite(TRIG_PIN, LOW);


    // ======================================
    // DISPLAY STARTUP INFORMATION
    // ======================================

    Serial.println();

    Serial.println("================================");

    Serial.println("ESP32 PLANT PROTECTION SYSTEM");

    Serial.println("================================");

    Serial.print("Device Code: ");

    Serial.println(DEVICE_CODE);


    // ======================================
    // CONNECT TO WIFI
    // ======================================

    connectWiFi();


    // ======================================
    // INITIALIZE SENSORS
    // ======================================

    Serial.println();

    Serial.println("Initializing sensors...");

    delay(2000);


    // ======================================
    // ESTABLISH INITIAL BASELINE
    // ======================================

    baselineDistance = readDistanceCM();

    if (baselineDistance >= 0) {

        Serial.print("Initial baseline: ");

        Serial.print(baselineDistance);

        Serial.println(" cm");

    } else {

        Serial.println(
            "Unable to establish baseline. "
            "Will retry during movement checks."
        );
    }


    Serial.println();

    Serial.println("System ready.");
}


// ==========================================
// MAIN LOOP
// ==========================================

void loop() {

    unsigned long currentMillis = millis();


    // ======================================
    // MOVEMENT DETECTION EVERY 200MS
    // ======================================

    if (
        currentMillis - lastMovementCheck >=
        MOVEMENT_INTERVAL
    ) {

        lastMovementCheck = currentMillis;

        checkMovement();
    }


    // ======================================
    // SENSOR READINGS EVERY 60 SECONDS
    // ======================================

    if (
        currentMillis - lastSensorReading >=
        SENSOR_INTERVAL
    ) {

        lastSensorReading = currentMillis;

        recordSensorReadings();
    }
}
