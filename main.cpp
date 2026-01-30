// ========================= main.cpp =========================
// GUI контроллера на ImGui
// Состав:
//  - COM подключение
//  - HEARTBEAT индикатор
//  - JOG (ручное движение)
//  - MOVE TO (переезд в координаты)
//  - LOG (фиксированная кнопка + скролл)
//  - LED (слайдеры с заливкой под текстом)
//
// МОЖНО МЕНЯТЬ БЕЗОПАСНО:
//  - размеры кнопок
//  - цвета
//  - отступы
//  - размеры окон/блоков
//
// НЕ ТРОГАТЬ БЕЗ ПОНИМАНИЯ:
//  - send_cmd
//  - serial.readLine
//  - heartbeat логику

#include <imgui.h>                 // ядро ImGui
#include <imgui_impl_glfw.h>       // привязка к GLFW
#include <imgui_impl_opengl3.h>    // рендер OpenGL
#include <GLFW/glfw3.h>            // окно и ввод
#include <GL/gl.h>                 // OpenGL

#include "serial.h"                // работа с COM портом

#include <vector>                  // контейнеры
#include <string>                  // строки
#include <chrono>                  // таймеры
#include <cmath>                   // round()

// ========================= STATE =========================

// COM порт
static SerialPort serial;
static bool connected = false;     // флаг подключения

// реальные координаты (приходят от контроллера)
static float pos_z = 0.0f;
static float pos_x = 0.0f;

// координаты для MOVE (вводятся руками)
static float move_z = 0.0f;
static float move_x = 0.0f;

// -------- HEARTBEAT --------
// используется для индикатора связи
static std::chrono::steady_clock::time_point last_hb;
static bool hb_ok = false;

// -------- JOG --------
static int jog_mode = 1;           // 0 = HOLD, 1 = STEP
static int step_idx = 2;           // индекс шага
static const char* step_labels[] = {"0.01","0.1","1","10"};
static const float step_values[]  = {0.01f,0.1f,1.0f,10.0f};

// -------- LED --------
static int led_r=0, led_g=0, led_b=0, led_ir=0, led_uv=0; // 0–255
static bool led_on=false;
static int impulse_ms=100;         // длительность импульса
static bool impulse_active=false;
static std::chrono::steady_clock::time_point impulse_start;

// -------- LOG --------
static std::vector<std::string> log_lines; // строки лога
static bool autoscroll=true;               // автопрокрутка

// ========================= HELPERS =========================

// перевод значения GUI (0–255) в проценты (0–100) для контроллера
static int led_gui_to_cli(int v)
{
    return (int)std::round(v * 100.0f / 255.0f);
}

// отправка команды в контроллер + логирование
static void send_cmd(const std::string& cmd)
{
    log_lines.push_back(">> " + cmd);   // лог исходящих команд
    serial.write(cmd + "\r\n");         // отправка в COM
}

// универсальная кнопка с цветом и скруглением
// size — размер кнопки (меняй тут габариты)
// col  — цвет кнопки (меняй яркость / цвет)
static bool styled_button(const char* txt, ImVec2 size, ImVec4 col)
{
    ImGui::PushStyleColor(ImGuiCol_Button, col);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
        ImVec4(col.x+0.1f,col.y+0.1f,col.z+0.1f,1)); // цвет при наведении
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, col);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 999); // радиус скругления
    bool r = ImGui::Button(txt, size);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    return r;
}

// -------- LED SLIDER --------
// Кастомный слайдер:
//  - заливка РИСУЕТСЯ ПОД текстом
//  - текст всегда читаемый
//  - цвет заливки задаётся параметром fill
static bool slider_send_int(const char* id, int* v, int min, int max, ImVec4 fill)
{
    ImGui::PushID(id);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->ChannelsSplit(2);           // 0 — фон, 1 — UI

    dl->ChannelsSetCurrent(1);      // рисуем сам слайдер (текст сверху)
    ImGui::SliderInt("##s", v, min, max, "%d");

    ImVec2 p0 = ImGui::GetItemRectMin(); // левый верх слайдера
    ImVec2 p1 = ImGui::GetItemRectMax(); // правый низ
    float t = float(*v - min) / float(max - min); // процент заполнения

    dl->ChannelsSetCurrent(0);      // рисуем заливку ПОД текстом
    dl->AddRectFilled(
        p0,
        ImVec2(p0.x + (p1.x - p0.x) * t, p1.y),
        IM_COL32(
            int(fill.x * 255),      // красный
            int(fill.y * 255),      // зелёный
            int(fill.z * 255),      // синий
            255                     // альфа = 255 (без прозрачности)
        ),
        4                           // скругление заливки
    );

    dl->ChannelsMerge();
    bool rel = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::PopID();
    return rel;
}

// ========================= MAIN =========================

int main()
{
    // ---------- ОКНО ----------
    glfwInit();
    GLFWwindow* window = glfwCreateWindow(
        1400, 900,                  // РАЗМЕР ОКНА — МЕНЯЙ ТУТ
        "Controller",
        nullptr, nullptr);
    glfwMakeContextCurrent(window);

    // ---------- IMGUI ----------
    ImGui::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window,true);
    ImGui_ImplOpenGL3_Init("#version 130");

    auto ports = SerialPort::listPorts();
    int port_idx=0;

    auto jog_hold_timer = std::chrono::steady_clock::now();
    last_hb = std::chrono::steady_clock::now();

    // ================= ОСНОВНОЙ ЦИКЛ =================
    while(!glfwWindowShouldClose(window))
    {
        glfwPollEvents();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        // ---------- ПРИЁМ ДАННЫХ ----------
        if(connected)
        {
            std::string l;
            if(serial.readLine(l))
            {
                log_lines.push_back("<< "+l);
                last_hb = std::chrono::steady_clock::now();
                hb_ok = true;

                // парс координат
                if(l.rfind("Z=",0)==0)
                    sscanf(l.c_str(),"Z=%fmm X=%fdeg",&pos_z,&pos_x);
            }
        }

        auto now = std::chrono::steady_clock::now();
        hb_ok = std::chrono::duration_cast<std::chrono::seconds>(
            now-last_hb).count() < 5;

        // ---------- ИМПУЛЬС LED ----------
        if(impulse_active)
        {
            if(std::chrono::duration_cast<std::chrono::milliseconds>(
                now-impulse_start).count()>=impulse_ms)
            {
                send_cmd("LED_OFF");
                impulse_active=false;
                led_on=false;
            }
        }

        ImGui::Begin("Controller");

        // ---------- HEARTBEAT ----------
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetWindowPos();
        dl->AddCircleFilled(
            {p.x + ImGui::GetWindowWidth() - 40, p.y + 40}, // позиция точки
            8,                                             // радиус
            hb_ok ? IM_COL32(0,255,0,255)
                  : IM_COL32(255,0,0,255)
        );

        // ---------- COM ----------
        ImGui::SetNextItemWidth(120);
        ImGui::Combo("##COM",&port_idx,
            [](void* d,int i,const char** o)
            {*o=((std::vector<std::string>*)d)->at(i).c_str(); return true;},
            &ports,ports.size());

        ImGui::SameLine();
        if(!connected)
        {
            if(styled_button("CONNECT",{120,30},{0.2f,0.6f,0.2f,1}))
                connected=serial.open(ports[port_idx],115200);
        }
        else
        {
            if(styled_button("DISCONNECT",{120,30},{0.7f,0.2f,0.2f,1}))
            { serial.close(); connected=false; }
        }

        ImGui::Separator();

      // ================= JOG =================
// Child-окно JOG размером 300x300
// ВСЕ координаты внутри считаются ОТНОСИТЕЛЬНО этого окна
ImGui::BeginChild("JOG", {300, 300}, true);

// Заголовок блока
ImGui::Text("JOG");

// Переключатель режима JOG:
// HOLD — непрерывная подача
// STEP — одиночный шаг
ImGui::RadioButton("HOLD", &jog_mode, 0);
ImGui::SameLine();
ImGui::RadioButton("STEP", &jog_mode, 1);

// Выбор шага перемещения
ImGui::Combo("Step", &step_idx, step_labels, 4);

// Текущее значение шага из массива
float step = step_values[step_idx];

// ---------------- ГЕОМЕТРИЯ КНОПОК ----------------

// bw — размер кнопки (ширина = высота)
// МЕНЯЕШЬ — кнопки станут больше или меньше
float bw = 56;

// gap — расстояние МЕЖДУ кнопками
// ВЛИЯЕТ и по горизонтали, и по вертикали
float gap = 6;

// cx — ЦЕНТР крестовины JOG по X
// Формула: (ширина окна - ширина кнопки) / 2
// ЕСЛИ НУЖНО СДВИНУТЬ ВЕСЬ JOG ВЛЕВО / ВПРАВО — ПРАВИШЬ ТОЛЬКО ТУТ
float cx = (ImGui::GetWindowWidth() - bw) * 0.5f;
// пример:
// float cx = (ImGui::GetWindowWidth() - bw) * 0.5f + 20; // сдвиг вправо
// float cx = (ImGui::GetWindowWidth() - bw) * 0.5f - 20; // сдвиг влево

// --------------------------------------------------

// Лямбда-функция отрисовки кнопки JOG
// t — текст на кнопке
// c — команда, отправляемая в контроллер
auto jog_btn = [&](const char* t, const std::string& c)
{
    // Рисуем кнопку размером bw x bw
    bool pressed = styled_button(t, {bw, bw}, {0.3f, 0.3f, 0.8f, 1});

    // STEP режим — команда уходит ОДИН РАЗ при нажатии
    if (jog_mode == 1 && pressed)
        send_cmd(c + std::to_string(step));

    // HOLD режим — команда уходит ПОКА кнопка зажата
    if (jog_mode == 0 && ImGui::IsItemActive())
    {
        if (std::chrono::duration_cast<std::chrono::milliseconds>(
                now - jog_hold_timer).count() > 150)
        {
            send_cmd(c + std::to_string(step));
            jog_hold_timer = now;
        }
    }
};

// ================= РАСКЛАДКА КНОПОК =================

// ----- ВЕРХНЯЯ КНОПКА (Z+) -----
// Устанавливаем X курсора в центр (cx)
// Y берётся текущий автоматически
ImGui::SetCursorPosX(cx);
jog_btn("Z+", "Z+");

// Вертикальный отступ между рядами
// УВЕЛИЧИВАЕШЬ gap — кнопки дальше друг от друга по Y
ImGui::Dummy({0, gap});

// ----- ЛЕВАЯ КНОПКА (CCW) -----
// X = центр - ширина кнопки - зазор
ImGui::SetCursorPosX(cx - bw - gap);
jog_btn("CCW", "X-");

// Располагаем следующую кнопку в той же строке
// gap — расстояние между CCW и CW
ImGui::SameLine(0, gap);

// ----- ПРАВАЯ КНОПКА (CW) -----
// X = центр + ширина кнопки + зазор
ImGui::SetCursorPosX(cx + bw + gap);
jog_btn("CW", "X+");

// Снова вертикальный отступ
ImGui::Dummy({0, gap});

// ----- НИЖНЯЯ КНОПКА (Z-) -----
// Та же X-координата, что и у Z+
ImGui::SetCursorPosX(cx);
jog_btn("Z-", "Z-");

// Закрываем Child-окно JOG
ImGui::EndChild();


        // ================= MOVE =================
// ================= MOVE =================
// Располагаем MOVE справа от предыдущего Child (JOG)
ImGui::SameLine();

// Child-окно MOVE размером 360x300
// ВСЕ координаты считаются относительно этого окна
ImGui::BeginChild("MOVE", {360, 300}, true);

// Заголовок блока
ImGui::Text("Move To");

// ---------------- ВЕРХНИЕ КНОПКИ ----------------

// Кнопка STOP
// Размер: 120x30
// Цвет: красный
// ЕСЛИ НУЖНО СДВИНУТЬ — см. SetCursorPosX / SameLine ниже
styled_button("STOP", {120, 30}, {0.8f, 0.2f, 0.2f, 1}) &&
    (send_cmd("STOP"), true);

// Размещаем следующую кнопку В ТОЙ ЖЕ СТРОКЕ
ImGui::SameLine();

// Кнопка POS
styled_button("POS", {120, 30}, {0.2f, 0.4f, 0.6f, 1}) &&
    (send_cmd("?POS"), true);

// ---------------- ТЕКУЩИЕ КООРДИНАТЫ ----------------

// Ширина поля ввода Z real
// МЕНЯЕШЬ 120 — поле станет шире/уAlready
        ImGui::Dummy({0, 8});
        ImGui::SetCursorPosX(160);
        ImGui::SetNextItemWidth(60);
        ImGui::InputFloat("Z real",&pos_z,0,0,"%.3f",ImGuiInputTextFlags_ReadOnly);
        ImGui::Dummy({0, 1});
        ImGui::SetCursorPosX(160);
        ImGui::SetNextItemWidth(60);
        ImGui::InputFloat("X real",&pos_x,0,0,"%.3f",ImGuiInputTextFlags_ReadOnly);

/// ---------------- ГЕОМЕТРИЯ MOVE ----------------

// bh — высота кнопок MOVE Z / MOVE X
// МЕНЯЕШЬ ЭТО — меняется высота кнопок
float bh = 30;

// ih — стандартная высота элементов ImGui
float ih = ImGui::GetFrameHeight();

// dy — вертикальный сдвиг для центрирования поля относительно кнопки
float dy = (bh - ih) * 0.3f;

// ---------------- MOVE Z ----------------

// Вертикальный сдвиг строки (поднять / опустить)
// МЕНЯЕШЬ ЧИСЛО — строка едет вверх / вниз
ImGui::SetCursorPosY(ImGui::GetCursorPosY() + dy - 50);

// Ширина поля ввода Z
ImGui::SetNextItemWidth(60);

// Поле ввода целевого Z
ImGui::InputFloat("##mz", &move_z);

// Кнопка MOVE Z в той же строке
ImGui::SameLine();

// Кнопка MOVE Z
styled_button("MOVE Z", {60, bh}, {0.2f, 0.4f, 0.8f, 1}) &&
    (send_cmd("Z" + std::to_string(move_z)), true);

// ---------------- MOVE X ----------------

// Вертикальное центрирование следующей строки
ImGui::SetCursorPosY(ImGui::GetCursorPosY() + dy);

// Ширина поля ввода X
ImGui::SetNextItemWidth(60);

// Поле ввода целевого X
ImGui::InputFloat("##mx", &move_x);

// Кнопка MOVE X в той же строке
ImGui::SameLine();

// Кнопка MOVE X
styled_button("MOVE X", {60, bh}, {0.2f, 0.4f, 0.8f, 1}) &&
    (send_cmd("X" + std::to_string(move_x)), true);

// ---------------- НИЖНИЕ КНОПКИ ----------------

// ================= USE CURRENT =================
// ЛОГИКА:
// 1. Берём текущие координаты pos_z / pos_x
// 2. ФИКСИРУЕМ их в локальные переменные
// 3. Копируем в поля ввода (чтобы пользователь видел значения)
// 4. Отправляем MOVE Z
// 5. СРАЗУ отправляем MOVE X
// Контроллер получает ДВЕ ОТДЕЛЬНЫЕ команды в буфер

if (styled_button("USE CURRENT", {150, 30}, {0.4f, 0.4f, 0.4f, 1}))
{
    // Фиксируем координаты ОДИН РАЗ
    float z = move_z;
    float x = move_x;

    // Обновляем поля ввода (UI)
    move_z = z;
    move_x = x;

    // Отправляем команды движения
    send_cmd("Z" + std::to_string(z));
    send_cmd("X" + std::to_string(x));
}

// Следующая кнопка в той же строке
ImGui::SameLine();

// ================= HOME =================
styled_button("HOME", {150, 30}, {0.6f, 0.6f, 0.6f, 1}) &&
    (send_cmd("HOME"), true);

        // Закрываем Child-окно MOVE
        ImGui::EndChild();

        // ================= LOG =================
        ImGui::SameLine();
        ImGui::BeginChild("LOG",{0,300},true);

        // КНОПКА ФИКСИРОВАНА — НЕ СКРОЛЛИТСЯ
        if(styled_button("CLEAR",{80,24},{0.5f,0.5f,0.5f,1}))
            log_lines.clear();

        ImGui::Separator();

        // СКРОЛЛ ТОЛЬКО ТУТ
        ImGui::BeginChild("LOG_SCROLL",{0,0},false);
        for(auto&s:log_lines) ImGui::TextUnformatted(s.c_str());
        if(autoscroll) ImGui::SetScrollHereY(1);
        ImGui::EndChild();

        ImGui::EndChild();

        // ================= LED =================
        ImGui::BeginChild("LED",{0,340},true);

        if(slider_send_int("R",&led_r,0,255,{1,0,0,1}))
            send_cmd("LED_R"+std::to_string(led_gui_to_cli(led_r)));
        if(slider_send_int("G",&led_g,0,255,{0,1,0,1}))
            send_cmd("LED_G"+std::to_string(led_gui_to_cli(led_g)));
        if(slider_send_int("B",&led_b,0,255,{0,0,1,1}))
            send_cmd("LED_B"+std::to_string(led_gui_to_cli(led_b)));
        if(slider_send_int("IR",&led_ir,0,255,{0.6f,0,0.6f,1}))
            send_cmd("LED_IR"+std::to_string(led_gui_to_cli(led_ir)));
        if(slider_send_int("UV",&led_uv,0,255,{0.4f,0,1,1}))
            send_cmd("LED_UV"+std::to_string(led_gui_to_cli(led_uv)));

        styled_button(led_on?"OFF":"ON",{120,32},
            led_on?ImVec4(1,0,0,1):ImVec4(0,1,0,1)) &&
            (led_on=!led_on, send_cmd(led_on?"LED_ON":"LED_OFF"),true);

        ImGui::SliderInt("Impulse ms",&impulse_ms,1,2000);

        if(!impulse_active && styled_button("IMPULSE",{160,34},{0.7f,0.5f,0.1f,1}))
        {
            impulse_active=true;
            impulse_start=now;
            led_on=true;
            send_cmd("LED_ON");
        }

        ImGui::EndChild();
        ImGui::End();

        // ---------- RENDER ----------
        ImGui::Render();
        int w,h; glfwGetFramebufferSize(window,&w,&h);
        glViewport(0,0,w,h);
        glClearColor(0.08f,0.08f,0.08f,1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    // ---------- SHUTDOWN ----------
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
