#include <WiFi.h>              // Librería para conexión WiFi en ESP32
#include <HTTPClient.h>        // Librería para realizar peticiones HTTP
#include <WiFiClientSecure.h>  // Librería para conexión HTTPS segura
#include <PubSubClient.h>      // Librería para comunicación MQTT
#include "DHT.h"               // Librería para el sensor DHT

// ======================================================
// CONFIGURACIÓN DEL SENSOR DHT11
// ======================================================
// Se define el pin de datos donde está conectado el sensor
#define DHTPIN 4

// Se indica el tipo de sensor utilizado
#define DHTTYPE DHT11

// Se crea el objeto del sensor DHT
DHT dht(DHTPIN, DHTTYPE);

// ======================================================
// CONFIGURACIÓN DE LA RED WIFI
// ======================================================
// Credenciales de la red a la que se conectará el ESP32
const char* ssid     = "ULV-ESTUDIANTES";
const char* password = "3STUDI4NT3S";

// ======================================================
// CONFIGURACIÓN DEL BROKER MQTT
// ======================================================
// Dirección del broker público HiveMQ y puerto de conexión
const char* mqtt_server = "broker.hivemq.com";
const int   mqtt_port   = 1883;

// Tópicos MQTT utilizados en este proyecto:
// - topic_temp: publica la temperatura leída por el sensor
// - topic_status: publica el estado del dispositivo (online)
const char* topic_temp   = "ulv/magdiel/dht11/temp";
const char* topic_status = "ulv/magdiel/dht11/status";

// ======================================================
// CONFIGURACIÓN DE INFLUXDB CLOUD
// ======================================================
// URL base del servicio InfluxDB Cloud
const char* influxUrl = "https://us-east-1-1.aws.cloud2.influxdata.com";

// Parámetros de autenticación y almacenamiento
String org    = "Mag_DH11";      // Organización creada en InfluxDB
String bucket = "SensorDH11";    // Bucket donde se almacenan los datos
String token  = "dv8Yq6Jl_j32E8pRQqg6352Q_YSgNZa76KV8kOy0JvX7lW9v1lr564VtQxzUyKnPFzi6JlkfPvrMmaApsI6DwA=="; // Token de acceso

// ======================================================
// CONFIGURACIÓN GENERAL DEL SISTEMA
// ======================================================
// Intervalo de lectura y envío de datos (3000 ms = 3 segundos)
const unsigned long READ_INTERVAL_MS = 3000;

// Variable para controlar el tiempo del último envío
unsigned long lastSend = 0;

// ======================================================
// CREACIÓN DE CLIENTES DE COMUNICACIÓN
// ======================================================
// Cliente seguro HTTPS para enviar datos a InfluxDB
WiFiClientSecure secureClient;

// Cliente WiFi normal para usar con MQTT
WiFiClient espClient;

// Cliente MQTT basado en el cliente WiFi
PubSubClient mqttClient(espClient);

// ======================================================
// FUNCIÓN: setup_wifi()
// DESCRIPCIÓN:
// Realiza la conexión inicial del ESP32 a la red WiFi.
// Intenta conectarse hasta 40 veces antes de marcar error.
// ======================================================
void setup_wifi() {
  Serial.println();
  Serial.print("Conectando a WiFi: ");
  Serial.println(ssid);

  // Configura el ESP32 en modo estación
  WiFi.mode(WIFI_STA);

  // Inicia la conexión con la red especificada
  WiFi.begin(ssid, password);

  int intentos = 0;

  // Espera hasta que la conexión se establezca
  while (WiFi.status() != WL_CONNECTED && intentos < 40) {
    delay(500);
    Serial.print(".");
    intentos++;
  }

  // Verifica si la conexión fue exitosa
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi conectado");
    Serial.print("IP ESP32: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nNo se pudo conectar al WiFi");
  }
}

// ======================================================
// FUNCIÓN: reconnect_wifi()
// DESCRIPCIÓN:
// Verifica si el ESP32 perdió conexión WiFi y, si es así,
// intenta reconectarse automáticamente.
// ======================================================
void reconnect_wifi() {
  // Si ya está conectado, no hace nada
  if (WiFi.status() == WL_CONNECTED) return;

  Serial.println("WiFi desconectado. Reconectando...");

  // Reinicia la conexión WiFi
  WiFi.disconnect();
  WiFi.begin(ssid, password);

  int intentos = 0;

  // Intenta reconectar hasta 20 veces
  while (WiFi.status() != WL_CONNECTED && intentos < 20) {
    delay(500);
    Serial.print(".");
    intentos++;
  }

  // Verifica resultado de la reconexión
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi reconectado");
    Serial.print("IP ESP32: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nNo se pudo reconectar al WiFi");
  }
}

// ======================================================
// FUNCIÓN: reconnect_mqtt()
// DESCRIPCIÓN:
// Intenta conectar el ESP32 al broker MQTT.
// Si no logra conectarse, espera 2 segundos y vuelve a intentar.
// ======================================================
void reconnect_mqtt() {
  while (!mqttClient.connected()) {
    Serial.print("Conectando a MQTT...");
    
    // Se genera un identificador único para el cliente MQTT
    String clientId = "ESP32_DHT11_";
    clientId += String((uint32_t)ESP.getEfuseMac(), HEX);

    // Intenta conectarse al broker
    if (mqttClient.connect(clientId.c_str())) {
      Serial.println(" conectado");

      // Publica mensaje de estado indicando que el dispositivo está en línea
      mqttClient.publish(topic_status, "online", true);
    } else {
      Serial.print(" fallo, rc=");
      Serial.print(mqttClient.state());
      Serial.println(" | reintentando en 2 segundos");
      delay(2000);
    }
  }
}

// ======================================================
// FUNCIÓN: sendToMQTT(float temp)
// PARÁMETRO:
// temp -> valor de temperatura leído por el sensor
//
// DESCRIPCIÓN:
// Publica la temperatura en el tópico MQTT configurado.
// Retorna true si el envío fue exitoso, false en caso contrario.
// ======================================================
bool sendToMQTT(float temp) {
  if (!mqttClient.connected()) {
    Serial.println("MQTT no conectado.");
    return false;
  }

  // Convierte la temperatura a texto con 2 decimales
  String payload = String(temp, 2);

  Serial.print("Publicando en MQTT [");
  Serial.print(topic_temp);
  Serial.print("]: ");
  Serial.println(payload);

  // Envía la temperatura al broker MQTT
  bool ok = mqttClient.publish(topic_temp, payload.c_str(), true);

  if (ok) {
    Serial.println("Dato enviado a MQTT correctamente.");
  } else {
    Serial.println("Error al enviar a MQTT.");
  }

  return ok;
}

// ======================================================
// FUNCIÓN: sendToInfluxDB(float temp)
// PARÁMETRO:
// temp -> valor de temperatura leído por el sensor
//
// DESCRIPCIÓN:
// Envía la temperatura a InfluxDB Cloud mediante una petición
// HTTP POST usando el formato line protocol.
// Retorna true si el código HTTP es 204, false en caso contrario.
// ======================================================
bool sendToInfluxDB(float temp) {
  // Verifica que exista conexión WiFi antes de enviar
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("No hay WiFi. No se envía a InfluxDB.");
    return false;
  }

  // Permite conexión HTTPS sin validar certificado
  secureClient.setInsecure();

  HTTPClient http;

  // Construcción de la URL de escritura para InfluxDB
  String url = String(influxUrl) +
               "/api/v2/write?org=" + org +
               "&bucket=" + bucket +
               "&precision=s";

  // Formato line protocol requerido por InfluxDB
  String data = "temperature,device=esp32 value=" + String(temp, 2);

  Serial.println("Enviando a InfluxDB...");
  Serial.print("URL: ");
  Serial.println(url);
  Serial.print("Body: ");
  Serial.println(data);

  // Inicia la conexión HTTPS
  http.begin(secureClient, url);

  // Agrega encabezados necesarios
  http.addHeader("Authorization", "Token " + token);
  http.addHeader("Content-Type", "text/plain; charset=utf-8");

  // Realiza la petición POST con los datos de temperatura
  int httpResponseCode = http.POST(data);

  // Guarda la respuesta del servidor
  String response = http.getString();

  Serial.print("HTTP code: ");
  Serial.println(httpResponseCode);

  // Si el código no es 204, muestra la respuesta de error
  if (httpResponseCode != 204) {
    Serial.print("Respuesta servidor: ");
    Serial.println(response);
  }

  // Finaliza la conexión HTTP
  http.end();

  return (httpResponseCode == 204);
}

// ======================================================
// FUNCIÓN: setup()
// DESCRIPCIÓN:
// Se ejecuta una sola vez al iniciar el ESP32.
// Inicializa la comunicación serial, el sensor DHT,
// la conexión WiFi y la configuración del broker MQTT.
// ======================================================
void setup() {
  // Inicializa la comunicación serial para monitoreo
  Serial.begin(115200);
  delay(1000);

  // Inicializa el sensor DHT11
  dht.begin();

  // Conexión inicial a la red WiFi
  setup_wifi();

  // Configura el servidor MQTT
  mqttClient.setServer(mqtt_server, mqtt_port);

  Serial.println("Sistema iniciado: ESP32 + DHT11 + MQTT + InfluxDB");
}

// ======================================================
// FUNCIÓN: loop()
// DESCRIPCIÓN:
// Se ejecuta continuamente.
// - Verifica y restablece WiFi si se pierde
// - Verifica y restablece MQTT si se pierde
// - Lee la temperatura cada 3 segundos
// - Envía la temperatura a MQTT e InfluxDB
// ======================================================
void loop() {
  // Mantiene la conexión WiFi activa
  reconnect_wifi();

  // Mantiene la conexión MQTT activa
  if (!mqttClient.connected()) {
    reconnect_mqtt();
  }

  // Mantiene la comunicación con el broker MQTT
  mqttClient.loop();

  // Control de tiempo para lectura periódica
  unsigned long now = millis();
  if (now - lastSend >= READ_INTERVAL_MS) {
    lastSend = now;

    // Lee la temperatura actual desde el sensor DHT11
    float temp = dht.readTemperature();

    // Verifica si la lectura fue válida
    if (isnan(temp)) {
      Serial.println("Error leyendo el DHT11. Lectura inválida.\n");
      return;
    }

    // Muestra la temperatura actual en el monitor serial
    Serial.print("Temperatura actual: ");
    Serial.print(temp);
    Serial.println(" °C");

    // Envía el dato a MQTT e InfluxDB
    bool mqttOk   = sendToMQTT(temp);
    bool influxOk = sendToInfluxDB(temp);

    // Muestra el resultado de ambos envíos
    Serial.print("Resultado MQTT: ");
    Serial.println(mqttOk ? "OK" : "ERROR");

    Serial.print("Resultado InfluxDB: ");
    Serial.println(influxOk ? "OK" : "ERROR");

    Serial.println("------------------------------------\n");
  }
}
