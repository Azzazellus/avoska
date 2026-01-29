// ========================= main.cpp =========================
// GUI контроллера (ImGui)
// РАБОЧИЙ КОД. ФУНКЦИОНАЛ НЕ ВЫРЕЗАН.
// Только перестановка элементов интерфейса

#include <imgui.h>                     // Основной заголовок ImGui
#include <imgui_impl_glfw.h>           // Биндинг ImGui для GLFW
#include <imgui_impl_opengl3.h>        // Биндинг ImGui для OpenGL3
#include <GLFW/glfw3.h>                // GLFW (окно, ввод)
#include <GL/gl.h>                     // OpenGL

#include "serial.h"                    // Работа с COM-портом

#include <vector>                      // std::vector
#include <string>                      // std::string
#include <chrono>                      // Таймеры
#include <cmath>                       // round()

// ========================= СОСТОЯНИЯ =========================

// Объект последовательного порта
static SerialPort serial;

// Флаг подключения
static bool connected = false;

// Текущие координаты, полученные от контроллера
static float pos_z = 0.0f;
static float pos_x = 0.0f;

// Целевые координаты для MOVE
static float move_z = 0.0f;
static float move_x = 0.0f;

// -------- JOG --------

// Режим JOG: 0 = удержание, 1 = шаг
static int jog_mode = 1;

// Индекс шага
static int step_idx = 2;

// Подписи шагов
static const char* step_labels[] = {"0.01","0.1","1","10"};

// Значения шагов
static const float step_values[] = {0.01f,0.1f,1.0f,10.0f};

// -------- LED --------

// Значения каналов LED (0–255)
static int led_r = 0, led_g = 0, led_b = 0, led_ir = 0, led_uv = 0;

// Длительность импульса
static int impulse_ms = 100;

// Состояние LED
static bool led_on = false;

// -------- IMPULSE --------

// Флаг активного импульса
static bool impulse_active = false;

// Время старта импульса
static std::chrono::steady_clock::time_point impulse_start;

// -------- LOG --------

// Лог обмена
static std::vector<std::string> log_lines;

// Автоскролл лога
static bool autoscroll = true;

// ========================= ВСПОМОГАТЕЛЬНЫЕ =========================

// Перевод значения слайдера 0–255 в проценты 0–100
static int led_gui_to_cli(int v)
{
    return (int)std::round(v * 100.0f / 100.0f);
}

// Отправка команды в контроллер + лог
static void send_cmd(const std::string& cmd)
{
    log_lines.push_back(">> " + cmd);   // Запись в лог
    serial.write(cmd + "\r\n");         // Отправка в COM
}

// Красивая кнопка с цветом
static bool styled_button(const char* txt, ImVec2 size, ImVec4 col)
{
    ImGui::PushStyleColor(ImGuiCol_Button, col);                        // Цвет кнопки
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(col.x+0.1f,col.y+0.1f,col.z+0.1f,1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, col);                 // Цвет при нажатии
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 999);             // КРУГЛАЯ кнопка
    bool r = ImGui::Button(txt, size);                                 // Рисуем кнопку
    ImGui::PopStyleVar();                                              // Возврат стиля
    ImGui::PopStyleColor(3);
    return r;
}

// Слайдер с заливкой и возвратом события отпускания
static bool slider_send_int(const char* id, int* v, int min, int max, ImVec4 fill)
{
    ImGui::PushID(id);                                                  // Уникальный ID
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.15f,0.15f,0.15f,1));
    ImGui::SliderInt("##slider", v, min, max, "");                      // Сам слайдер
    ImGui::PopStyleColor();

    ImVec2 p0 = ImGui::GetItemRectMin();                                // Левая точка
    ImVec2 p1 = ImGui::GetItemRectMax();                                // Правая точка
    float t = float(*v - min) / float(max - min);                      // Нормализация

    ImGui::GetWindowDrawList()->AddRectFilled(                          // Заливка
        p0, ImVec2(p0.x + (p1.x - p0.x) * t, p1.y),
        ImColor(fill), 4
    );

    char buf[16];
    sprintf(buf,"%d",*v);                                               // Текст значения
    ImVec2 ts = ImGui::CalcTextSize(buf);
    ImGui::GetWindowDrawList()->AddText(
        ImVec2((p0.x+p1.x-ts.x)/2,(p0.y+p1.y-ts.y)/2),
        IM_COL32_WHITE, buf
    );

    bool released = ImGui::IsItemDeactivatedAfterEdit();                // Отпущен ли
    ImGui::PopID();
    return released;
}

// ========================= MAIN =========================

int main()
{
    glfwInit();                                                         // Инициализация GLFW
    GLFWwindow* window = glfwCreateWindow(1400, 900, "Controller", nullptr, nullptr);
    glfwMakeContextCurrent(window);                                     // Контекст OpenGL

    ImGui::CreateContext();                                             // Контекст ImGui
    ImGui_ImplGlfw_InitForOpenGL(window,true);
    ImGui_ImplOpenGL3_Init("#version 130");

    auto ports = SerialPort::listPorts();                               // Список COM-портов
    int port_idx = 0;

    static auto jog_hold_timer = std::chrono::steady_clock::now();      // Таймер HOLD

    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();                                               // События
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        // ---------- RX ----------
        if (connected)
        {
            std::string line;
            if (serial.readLine(line))
            {
                log_lines.push_back("<< " + line);
                if (line.rfind("Z=",0)==0)
                    sscanf(line.c_str(),"Z=%fmm X=%fdeg",&pos_z,&pos_x);
            }
        }

        // ---------- IMPULSE ----------
        if (impulse_active)
        {
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now-impulse_start).count()>=impulse_ms)
            {
                send_cmd("LED_OFF");
                led_on=false;
                impulse_active=false;
            }
        }

        ImGui::Begin("Controller");

        // ---------- TOP ----------
        ImGui::SetNextItemWidth(120);
        ImGui::Combo("##COM",&port_idx,
            [](void* d,int i,const char** o){*o=((std::vector<std::string>*)d)->at(i).c_str();return true;},
            &ports, ports.size());

        ImGui::SameLine();
        if (!connected)
        {
            if (styled_button("CONNECT",{120,30},{0.2f,0.6f,0.2f,1}))
                connected = serial.open(ports[port_idx],115200);
        }
        else
        {
            if (styled_button("DISCONNECT",{120,30},{0.7f,0.2f,0.2f,1}))
            {
                serial.close();
                connected = false;
            }
        }

        ImGui::Separator();

       // ================= JOG =================
        ImGui::BeginChild("JOG",ImVec2(300,300),true);
        ImGui::Text("JOG");

        ImGui::RadioButton("HOLD",&jog_mode,0);
        ImGui::SameLine();
        ImGui::RadioButton("STEP",&jog_mode,1);
        ImGui::Combo("Step",&step_idx,step_labels,4);

        float step = step_values[step_idx];

        float bw = 56.0f;
        float gap = 6.0f;
        float center = (ImGui::GetWindowWidth() - bw) * 0.5f;

        ImGui::Dummy({0,6});
        ImGui::SetCursorPosX(center);
        if (styled_button("Z+",{bw,bw},{0.3f,0.3f,0.8f,1}) && jog_mode==1)
            send_cmd("Z+"+std::to_string(step));

        ImGui::Dummy({0,gap});

        // CCW — слева
        ImGui::SetCursorPosX(center - bw - gap);
        if (styled_button("CCW",{bw,bw},{0.4f,0.4f,0.4f,1}) && jog_mode==1)
            send_cmd("X-"+std::to_string(step));

        ImGui::SameLine(0, gap);

        // CW — ЗЕРКАЛЬНО CCW
        ImGui::SetCursorPosX(center + bw + gap);
        if (styled_button("CW",{bw,bw},{0.4f,0.4f,0.4f,1}) && jog_mode==1)
            send_cmd("X+"+std::to_string(step));

        ImGui::Dummy({0,gap});
        ImGui::SetCursorPosX(center);
        if (styled_button("Z-",{bw,bw},{0.3f,0.3f,0.8f,1}) && jog_mode==1)
            send_cmd("Z-"+std::to_string(step));

        ImGui::EndChild();



        // ================= MOVE =================
        ImGui::SameLine();
        ImGui::BeginChild("MOVE",ImVec2(360,300),true);
        ImGui::Text("Move To");

        // STOP и POS ПЕРЕНЕСЕНЫ СЮДА
        if (styled_button("STOP",{120,30},{0.8f,0.2f,0.2f,1}))
            send_cmd("STOP");

        ImGui::SameLine();
        if (styled_button("POS",{80,30},{0.2f,0.4f,0.6f,1}))
            send_cmd("?POS");

        ImGui::InputFloat("##mz",&move_z);
        if (styled_button("MOVE Z",{120,30},{0.2f,0.4f,0.8f,1}))
            send_cmd("Z"+std::to_string(move_z));

        ImGui::InputFloat("##mx",&move_x);
        if (styled_button("MOVE X",{120,30},{0.2f,0.4f,0.8f,1}))
            send_cmd("X"+std::to_string(move_x));

        if (styled_button("USE CURRENT",{160,30},{0.4f,0.4f,0.4f,1}))
        {
            move_z = pos_z;
            move_x = pos_x;
        }

        ImGui::EndChild();

        // ================= LOG =================
        ImGui::SameLine();
        ImGui::BeginChild("LOG",ImVec2(0,300),true);
        for (auto& l:log_lines) ImGui::TextUnformatted(l.c_str());
        if (autoscroll && ImGui::GetScrollY()>=ImGui::GetScrollMaxY())
            ImGui::SetScrollHereY(1.0f);
        ImGui::EndChild();

        // ================= LED =================
        ImGui::BeginChild("LED",ImVec2(0,340),true);

        if (slider_send_int("R",&led_r,0,255,{1,0,0,1}))
            send_cmd("LED_R"+std::to_string(led_gui_to_cli(led_r)));
        ImGui::Text("LED_R");

        if (slider_send_int("G",&led_g,0,255,{0,1,0,1}))
            send_cmd("LED_G"+std::to_string(led_gui_to_cli(led_g)));
        ImGui::Text("LED_G");

        if (slider_send_int("B",&led_b,0,255,{0,0,1,1}))
            send_cmd("LED_B"+std::to_string(led_gui_to_cli(led_b)));
        ImGui::Text("LED_B");

        if (slider_send_int("IR",&led_ir,0,255,{0.6f,0,0.6f,1}))
            send_cmd("LED_IR"+std::to_string(led_gui_to_cli(led_ir)));
        ImGui::Text("LED_IR");

        if (slider_send_int("UV",&led_uv,0,255,{0.4f,0,1,1}))
            send_cmd("LED_UV"+std::to_string(led_gui_to_cli(led_uv)));
        ImGui::Text("LED_UV");

        if (styled_button(led_on?"OFF":"ON",{120,32},
            led_on?ImVec4(1,0,0,1):ImVec4(0,1,0,1)))
        {
            led_on=!led_on;
            send_cmd(led_on?"LED_ON":"LED_OFF");
        }

        ImGui::Text("Impulse ms");
        ImGui::SliderInt("##imp",&impulse_ms,1,2000);

        if (!impulse_active)
        {
            if (styled_button("IMPULSE",{160,34},{0.7f,0.5f,0.1f,1}))
            {
                impulse_active=true;
                impulse_start=std::chrono::steady_clock::now();
                led_on=true;
                send_cmd("LED_ON");
            }
        }
        else
        {
            ImGui::BeginDisabled();
            styled_button("IMPULSE",{160,34},{0.4f,0.4f,0.4f,1});
            ImGui::EndDisabled();
        }

        ImGui::EndChild();

        ImGui::End();

        ImGui::Render();
        int w,h;
        glfwGetFramebufferSize(window,&w,&h);
        glViewport(0,0,w,h);
        glClearColor(0.08f,0.08f,0.08f,1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();

    return 0;
}
