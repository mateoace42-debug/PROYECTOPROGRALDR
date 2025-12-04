const int pinLDR = A0;
const int pinBoton = 2;
const int pinLed = 3; // <--- NUEVO PIN LED

int estadoLed = 1; // 1 = Encendido (empezamos leyendo)

void setup() {
  Serial.begin(9600);
  pinMode(pinBoton, INPUT_PULLUP);
  pinMode(pinLed, OUTPUT);
  digitalWrite(pinLed, HIGH); // Empezamos encendido
}

void loop() {
  // 1. ESCUCHAR A LA PC (¿Me mandaron ordenes?)
  if (Serial.available() > 0) {
    char orden = Serial.read();
    if (orden == '1') {
      estadoLed = 1;
      digitalWrite(pinLed, HIGH);
    } 
    else if (orden == '0') {
      estadoLed = 0;
      digitalWrite(pinLed, LOW);
    }
  }

  // 2. ENVIAR DATOS A LA PC
  int luz = analogRead(pinLDR);
  int btn = digitalRead(pinBoton) == LOW ? 1 : 0;

  Serial.print("<");
  Serial.print(luz);
  Serial.print(",");
  Serial.print(btn);
  Serial.println(">");

  delay(40);
}
