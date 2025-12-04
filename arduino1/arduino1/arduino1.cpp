#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS

#include "raylib.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"
#include "serialib.h"

#include <iostream>
#include <string>
#include <thread>
#include <mutex>
#include <atomic>

// =========================================================
// CLASE LED (NUEVA) - Indicador Virtual
// =========================================================
class Led {
private:
    int x, y;
    int radio;
    Color colorOn;
    Color colorOff;
    bool encendido;

public:
    Led(int posX, int posY, int r, Color on, Color off) {
        x = posX;
        y = posY;
        radio = r;
        colorOn = on;
        colorOff = off;
        encendido = true;
    }

    void SetEstado(bool estado) {
        encendido = estado;
    }

    void Dibujar() {
        // Dibujamos el LED
        DrawCircle(x, y, (float)radio, encendido ? colorOn : colorOff);

        // Un borde y brillo para que se vea bonito
        DrawCircleLines(x, y, (float)radio, BLACK);
        if (encendido) {
            DrawCircleGradient(x, y, (float)(radio / 1.5), WHITE, Fade(colorOn, 0.0f));
        }

        const char* texto = encendido ? "SISTEMA ACTIVO" : "EN PAUSA";
        DrawText(texto, x - MeasureText(texto, 10) / 2, y + radio + 5, 10, BLACK);
    }
};

// =========================================================
// CLASE BOTON (La misma de antes)
// =========================================================
class Boton {
private:
    Rectangle bounds;
    const char* texto;
    bool estadoPausa;

public:
    Boton(float x, float y, float w, float h, const char* text) {
        bounds = { x, y, w, h };
        texto = text;
        estadoPausa = false;
    }

    bool Actualizar() {
        bool clickeado = false;
        Vector2 mouse = GetMousePosition();
        if (CheckCollisionPointRec(mouse, bounds) && IsMouseButtonPressed(MOUSE_LEFT_BUTTON)) {
            estadoPausa = !estadoPausa;
            clickeado = true;
        }

        Color c = estadoPausa ? RED : BLUE;
        const char* t = estadoPausa ? "REANUDAR" : texto;
        DrawRectangleRec(bounds, c);
        DrawRectangleLinesEx(bounds, 2, DARKBLUE);
        int tw = MeasureText(t, 20);
        DrawText(t, (int)(bounds.x + bounds.width / 2 - tw / 2), (int)(bounds.y + bounds.height / 2 - 10), 20, WHITE);
        return clickeado;
    }

    void SetPausa(bool p) { estadoPausa = p; }
    bool EstaPausado() const { return estadoPausa; }
};

// =========================================================
// CLASE SENSOR (Con Mutex para Serial y Escritura)
// =========================================================
class SensorLDR {
private:
    serialib serial;
    std::thread workerThread;
    std::mutex dataMutex;
    std::mutex serialMutex; // <--- NUEVO: Protege el puerto serial
    std::atomic<bool> running;
    std::atomic<bool> connected;

    int valorLuz;
    int estadoBotonFisico;

    void ReadingLoop() {
        char charLeido;
        std::string bufferAcumulado = "";
        bool grabando = false;

        while (running) {
            if (connected) {
                // BLOQUEO EL PUERTO PARA LEER UN CARACTER
                // Usamos lock_guard en un scope pequeño para soltarlo rápido
                int status = 0;
                {
                    std::lock_guard<std::mutex> lock(serialMutex);
                    status = serial.readChar(&charLeido, 10);
                }

                if (status == 1) {
                    if (charLeido == '<') {
                        bufferAcumulado = "";
                        grabando = true;
                    }
                    else if (charLeido == '>') {
                        grabando = false;
                        ProcesarPaquete(bufferAcumulado);
                    }
                    else if (grabando) {
                        bufferAcumulado += charLeido;
                    }
                }
            }
            else {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
    }

    void ProcesarPaquete(std::string datos) {
        size_t pos = datos.find(',');
        if (pos != std::string::npos) {
            try {
                int luz = std::stoi(datos.substr(0, pos));
                int btn = std::stoi(datos.substr(pos + 1));
                if (luz >= 0 && luz <= 1024) {
                    std::lock_guard<std::mutex> lock(dataMutex);
                    valorLuz = luz;
                    estadoBotonFisico = btn;
                }
            }
            catch (...) {}
        }
    }

public:
    SensorLDR() : valorLuz(0), estadoBotonFisico(0), running(true), connected(false) {
        workerThread = std::thread(&SensorLDR::ReadingLoop, this);
    }

    ~SensorLDR() {
        running = false;
        if (workerThread.joinable()) workerThread.join();
        if (serial.isDeviceOpen()) serial.closeDevice();
    }

    bool Conectar(const char* puerto) {
        std::lock_guard<std::mutex> lock(serialMutex); // Protegemos la conexión también
        if (serial.isDeviceOpen()) serial.closeDevice();
        connected = false;
        { std::lock_guard<std::mutex> lockData(dataMutex); valorLuz = 0; estadoBotonFisico = 0; }

        if (serial.openDevice(puerto, 9600) == 1) {
            connected = true;
            return true;
        }
        return false;
    }

    void ObtenerDatos(int& luz, int& btn) {
        std::lock_guard<std::mutex> lock(dataMutex);
        luz = valorLuz;
        btn = estadoBotonFisico;
    }

    // --- NUEVO MÉTODO PARA ENVIAR COMANDOS ---
    void EnviarEstadoLed(bool encender) {
        if (!connected) return;

        char comando = encender ? '1' : '0';

        // Bloqueamos el mutex para escribir de forma segura sin chocar con la lectura
        std::lock_guard<std::mutex> lock(serialMutex);
        serial.writeChar(comando);
    }

    bool EstaConectado() const { return connected; }
};

// =========================================================
// MAIN
// =========================================================
int main() {
    InitWindow(700, 750, "Sistema Completo LDR + LED Bidireccional");
    InitAudioDevice();

    // --- INTENTA CARGAR SONIDO (Ajusta la ruta si falla) ---
    Sound sonidoAlarma = LoadSound("C:\\Users\\Mat\\Downloads\\alerta.mp3");

    SetTargetFPS(60);

    SensorLDR sensor;
    Boton botonVirtual(150, 630, 300, 50, "PAUSAR SISTEMA");

    // Instanciamos el LED Virtual (arriba a la derecha)
    Led ledVirtual(550, 50, 20, GREEN, GRAY);

    // UI Vars
    bool dropdownEditMode = false;
    int activePortIndex = 0;
    int lastPortIndex = -1;
    const char* portOptions = "COM1;COM2;COM3;COM4;COM5;COM6;COM7;COM8";
    const char* portNames[] = { "\\\\.\\COM1", "\\\\.\\COM2", "\\\\.\\COM3", "\\\\.\\COM4", "\\\\.\\COM5", "\\\\.\\COM6", "\\\\.\\COM7", "\\\\.\\COM8" };
    Rectangle dropdownBounds = { 20, 20, 150, 30 };
    std::string statusMsg = "Desconectado";

    float limiteLuz = 300.0f;
    int lecturaCongelada = 0;
    int lastBotonFisico = 0;

    // Para no saturar el puerto enviando '1' mil veces, guardamos el ultimo estado enviado
    bool ultimoEstadoLedEnviado = true;

    while (!WindowShouldClose()) {

        // 1. Conexión
        if (activePortIndex != lastPortIndex) {
            if (sensor.Conectar(portNames[activePortIndex]))
                statusMsg = TextFormat("Conectado a COM%d", activePortIndex + 1);
            else
                statusMsg = "Error puerto";
            lastPortIndex = activePortIndex;
        }

        // 2. Datos
        int luzRaw, btnRaw;
        sensor.ObtenerDatos(luzRaw, btnRaw);

        // 3. Lógica Botón
        if (btnRaw == 1 && lastBotonFisico == 0) {
            botonVirtual.SetPausa(!botonVirtual.EstaPausado());
        }
        lastBotonFisico = btnRaw;

        bool pausado = botonVirtual.EstaPausado();

        // --- 4. LOGICA LED (BIDIRECCIONAL) ---
        // Si NO está pausado -> Sistema Activo -> LED ON ('1')
        // Si ESTÁ pausado -> Sistema Inactivo -> LED OFF ('0')
        bool sistemaActivo = !pausado;

        // Actualizamos LED Virtual
        ledVirtual.SetEstado(sistemaActivo);

        // Actualizamos LED Físico (Solo si cambió el estado para no spamear al puerto)
        if (sistemaActivo != ultimoEstadoLedEnviado) {
            sensor.EnviarEstadoLed(sistemaActivo);
            ultimoEstadoLedEnviado = sistemaActivo;
        }

        // 5. Gestión de Valor Congelado
        if (sistemaActivo) lecturaCongelada = luzRaw;
        int valorFinal = lecturaCongelada;

        // 6. Alarma
        bool oscuridad = (valorFinal < (int)limiteLuz); // <--- OJO: Ajusta < o > según tu sensor
        bool alarmaOn = oscuridad && sensor.EstaConectado() && sistemaActivo;

        if (alarmaOn) {
            if (!IsSoundPlaying(sonidoAlarma)) PlaySound(sonidoAlarma);
        }
        else {
            if (IsSoundPlaying(sonidoAlarma)) StopSound(sonidoAlarma);
        }

        // --- DIBUJO ---
        BeginDrawing();
        ClearBackground(RAYWHITE);

        GuiGroupBox({ 10, 10, 450, 50 }, "Conexion"); // Hice mas chico el grupo para que quepa el LED
        if (GuiDropdownBox(dropdownBounds, portOptions, &activePortIndex, dropdownEditMode)) dropdownEditMode = !dropdownEditMode;
        DrawText(statusMsg.c_str(), 180, 25, 20, sensor.EstaConectado() ? DARKGREEN : RED);

        // DIBUJAR LED VIRTUAL
        ledVirtual.Dibujar();

        GuiGroupBox({ 10, 80, 580, 70 }, "Configuracion");
        GuiSlider({ 30, 110, 400, 20 }, "0", "1023", &limiteLuz, 0, 1023);
        DrawText(TextFormat("Limite: %d", (int)limiteLuz), 480, 110, 20, MAROON);

        Color bg = alarmaOn ? RED : (pausado ? LIGHTGRAY : GREEN);
        DrawRectangle(150, 180, 300, 250, bg);
        DrawText(TextFormat("%04d", valorFinal), 220, 250, 70, WHITE);

        const char* txtEstado = pausado ? "PAUSADO" : (oscuridad ? "ALERTA" : "L. NORMAL");
        DrawText(txtEstado, 230, 350, 20, WHITE);

        DrawRectangle(50, 460, 500, 20, GRAY);
        int barW = (valorFinal * 500) / 1023;
        if (barW > 500) barW = 500;
        DrawRectangle(50, 460, barW, 20, alarmaOn ? RED : BLUE);
        int xLim = 50 + ((int)limiteLuz * 500) / 1023;
        DrawLine(xLim, 450, xLim, 490, BLACK);

        DrawText("Boton Fisico:", 20, 520, 20, DARKGRAY);
        DrawCircle(180, 530, 10, (btnRaw == 1) ? RED : LIGHTGRAY);

        botonVirtual.Actualizar();

        EndDrawing();
    }

    UnloadSound(sonidoAlarma);
    CloseAudioDevice();
    CloseWindow();

    return 0;
}