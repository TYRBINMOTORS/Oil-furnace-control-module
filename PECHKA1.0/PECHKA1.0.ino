#include <Servo.h>

// --- НАСТРОЙКИ ПИНОВ ---
const int thermistorPin = A0;  // Пин термистора
const int servoPin = 9;        // Пин сервопривода
const int buzzerPin = 12;      // Пин для пищалки (зуммера)
const int relayPin = 11;       // Пин для управления реле

// --- НАСТРОЙКИ НАПРАВЛЕНИЯ И ПЛАВНОСТИ ---
const bool reverseDirection = false; // true - инвертировать направление серво, false - обычное
const int servoSpeedDelay = 15;      // Интервал в мс между шагами серво (вместо delay)
const int deadband = 2;              // Зона нечувствительности в градусах

// --- ВАШИ НАСТРОЙКИ ПОРОГОВ И УГЛОВ ---
const int tempMinADC = 0;      // Ваш нижний порог термистора
const int tempMaxADC = 100;    // Ваш верхний порог термистора
const int servoMinAngle = 0;   // Ваш минимальный угол серво
const int servoMaxAngle = 160; // Ваш максимальный угол серво

// --- ПОРОГ ТРЕВОГИ И ТАЙМИНГИ ---
const int alarmThreshold = 10;        // Порог срабатывания тревоги
const unsigned long alarmPause = 10000; // Пауза после проигрывания SOS ( секунд в мс)

Servo myServo;                 
int currentAngle = 0;          
float filteredADC = 0.0;       

// --- НАСТРОЙКИ СИГНАЛА SOS ---
const int dotLen = 150; 
const int sosPattern[] = {
  1, 0, 1, 0, 1, 0,                   // S (...)
  1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, // O (---)
  1, 0, 1, 0, 1, 0,                   // S (...)
  0, 0, 0, 0, 0, 0                    // Короткая пауза в конце фразы
};
const int sosSteps = sizeof(sosPattern) / sizeof(sosPattern[0]);

// Переменные состояний для таймеров
int currentSosStep = 0;
unsigned long lastBuzzerStepTime = 0;
unsigned long lastServoStepTime = 0;
unsigned long alarmTimer = 0;

enum AlarmState { IDLE, PLAYING_SOS, PAUSE };
AlarmState currentAlarmState = IDLE;

void setup() {
  Serial.begin(9600);          
  myServo.attach(servoPin);    
  
  pinMode(buzzerPin, OUTPUT);  
  digitalWrite(buzzerPin, LOW); 
  pinMode(relayPin, OUTPUT);
  digitalWrite(relayPin, LOW); 
  
  filteredADC = analogRead(thermistorPin);
  int startADC = constrain((int)filteredADC, tempMinADC, tempMaxADC);
  if (reverseDirection) {
    currentAngle = map(startADC, tempMinADC, tempMaxADC, servoMaxAngle, servoMinAngle);
  } else {
    currentAngle = map(startADC, tempMinADC, tempMaxADC, servoMinAngle, servoMaxAngle);
  }
  myServo.write(currentAngle);
}

void loop() {
  unsigned long currentMillis = millis();

  // 1. Считываем значение термистора и фильтруем
  int rawADC = analogRead(thermistorPin);
  filteredADC = (filteredADC * 0.9) + (rawADC * 0.1);
  int smoothADC = (int)filteredADC;
  
  // 2. УПРАВЛЕНИЕ РЕЛЕ (работает всегда по порогу 10, независимо от пищалки)
  if (rawADC <= alarmThreshold) {
    digitalWrite(relayPin, HIGH); 
  } else {
    digitalWrite(relayPin, LOW);  
  }

  // 3. АВТОМАТ ИСПРАВНОЙ ТРЕВОГИ ДЛЯ ПИЩАЛКИ
  switch (currentAlarmState) {
    case IDLE:
      // Ждем, пока температура упадет до порога
      if (rawADC <= alarmThreshold) {
        currentSosStep = 0;
        currentAlarmState = PLAYING_SOS;
        lastBuzzerStepTime = currentMillis;
      } else {
        digitalWrite(buzzerPin, LOW);
      }
      break;

    case PLAYING_SOS:
      // Проигрываем SOS ровно 1 раз шаг за шагом
      if (currentMillis - lastBuzzerStepTime >= dotLen) {
        digitalWrite(buzzerPin, sosPattern[currentSosStep] == 1 ? HIGH : LOW);
        currentSosStep++;
        
        // Если проиграли весь массив SOS до конца
        if (currentSosStep >= sosSteps) {
          digitalWrite(buzzerPin, LOW); // Выключаем звук
          alarmTimer = currentMillis;   // Засекаем 20 секунд
          currentAlarmState = PAUSE;    // Переходим в режим ожидания
        }
        lastBuzzerStepTime = currentMillis;
      }
      break;

    case PAUSE:
      // Держим паузу 20 секунд, реле при этом продолжает работать, если температура низкая
      if (currentMillis - alarmTimer >= alarmPause) {
        // 20 секунд прошло. Если всё еще авария — запускаем SOS снова, если нет — уходим в режим ожидания
        if (rawADC <= alarmThreshold) {
          currentSosStep = 0;
          currentAlarmState = PLAYING_SOS;
          lastBuzzerStepTime = currentMillis;
        } else {
          currentAlarmState = IDLE;
        }
      }
      break;
  }
  
  // 4. ПЛАВНОЕ ДВИЖЕНИЕ СЕРВОПРИВОДА (БЕЗ DELAY)
  int constrainedADC = constrain(smoothADC, tempMinADC, tempMaxADC);
  int targetAngle;
  if (reverseDirection) {
    targetAngle = map(constrainedADC, tempMinADC, tempMaxADC, servoMaxAngle, servoMinAngle);
  } else {
    targetAngle = map(constrainedADC, tempMinADC, tempMaxADC, servoMinAngle, servoMaxAngle);
  }

  if (currentMillis - lastServoStepTime >= servoSpeedDelay) {
    if (abs(currentAngle - targetAngle) > deadband) {
      if (currentAngle < targetAngle) {
        currentAngle++;
        myServo.write(currentAngle);
      } 
      else if (currentAngle > targetAngle) {
        currentAngle--;
        myServo.write(currentAngle);
      }
    }
    lastServoStepTime = currentMillis;
  }

  // 5. Вывод данных в Монитор порта
  static unsigned long lastPrint = 0;
  if (currentMillis - lastPrint > 300) {
    Serial.print("Raw: "); Serial.print(rawADC);
    Serial.print(" | Smooth: "); Serial.print(smoothADC);
    Serial.print(" | Cur Angle: "); Serial.print(currentAngle);
    Serial.print(" | State: ");
    
    if (currentAlarmState == IDLE) Serial.println("OK");
    else if (currentAlarmState == PLAYING_SOS) Serial.println("ALARM: PLAYING SOS");
    else if (currentAlarmState == PAUSE) Serial.println("ALARM: 10 WAIT PAUSE");
    
    lastPrint = currentMillis;
  }
}