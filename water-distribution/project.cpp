#include <windows.h>
#include <gl/gl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef VK_OEM_PLUS
#define VK_OEM_PLUS 0xBB
#endif

#ifndef VK_OEM_MINUS
#define VK_OEM_MINUS 0xBD
#endif

const int WIDTH = 1100;
const int HEIGHT = 720;
const int HOUSE_COUNT = 5;
const int HISTORY_SIZE = 160;

struct Vec2 {
    float x;
    float y;

    Vec2() : x(0.0f), y(0.0f) {}
    Vec2(float px, float py) : x(px), y(py) {}
};

struct Color {
    float r;
    float g;
    float b;

    Color() : r(0.0f), g(0.0f), b(0.0f) {}
    Color(float pr, float pg, float pb) : r(pr), g(pg), b(pb) {}
};

struct Segment {
    Vec2 a;
    Vec2 b;
    int active;
};

HDC g_hdc = 0;
HGLRC g_hrc = 0;
HWND g_hwnd = 0;
GLuint g_fontBase = 0;
bool g_running = true;

float g_time = 0.0f;
float g_flowOffset = 0.0f;
float g_sourceLevel = 86.0f;
float g_tankLevel = 48.0f;
float g_pressure = 42.0f;
float g_flowRate = 0.0f;
float g_pumpSpeed = 65.0f;
float g_produced = 0.0f;
float g_delivered = 0.0f;
float g_lost = 0.0f;
float g_energy = 0.0f;
float g_overflow = 0.0f;
float g_historyTank[HISTORY_SIZE];
float g_historyPressure[HISTORY_SIZE];
float g_historyFlow[HISTORY_SIZE];
float g_historyPump[HISTORY_SIZE];
float g_historyTimer = 0.0f;
int g_historyIndex = 0;
int g_historyCount = 0;
int g_pumpOn = 1;
int g_intakeValve = 1;
int g_supplyValve = 1;
int g_leakOn = 0;
int g_nightMode = 0;
int g_showHelp = 0;
int g_started = 0;
int g_cameraMode = 0;
int g_emptyAlarmPlayed = 0;
int g_houseOn[HOUSE_COUNT] = {1, 1, 1, 1, 1};

float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

float lerpf(float a, float b, float t) {
    return a + (b - a) * t;
}

int openHouseCount() {
    int count = 0;
    for (int i = 0; i < HOUSE_COUNT; ++i) {
        if (g_houseOn[i]) ++count;
    }
    return count;
}

int pumpReady() {
    return g_pumpOn && g_intakeValve && g_sourceLevel > 1.0f;
}

int tankCanSupply() {
    return g_supplyValve && g_tankLevel > 1.0f && openHouseCount() > 0;
}

int tankEmpty() {
    return g_tankLevel <= 0.1f;
}

int tankOverflowing() {
    return g_tankLevel >= 99.5f && pumpReady();
}

void setHouseDemand(int count) {
    for (int i = 0; i < HOUSE_COUNT; ++i) {
        g_houseOn[i] = i < count;
    }
}

Color pressureColor() {
    if (g_pressure < 15.0f || tankEmpty()) return Color(0.86f, 0.10f, 0.08f);
    if (g_pressure < 25.0f) return Color(0.95f, 0.78f, 0.12f);
    return Color(0.04f, 0.43f, 0.82f);
}

Color scadaColor() {
    if (tankEmpty()) return Color(0.93f, 0.07f, 0.05f);
    if (g_leakOn) return Color(0.93f, 0.07f, 0.05f);
    if (tankOverflowing()) return Color(1.0f, 0.48f, 0.10f);
    if (g_pressure < 25.0f) return Color(0.95f, 0.78f, 0.12f);
    return Color(0.12f, 0.82f, 0.28f);
}

const char *scadaStatus() {
    if (tankEmpty()) return "EMERGENCY";
    if (g_leakOn) return "LEAK DETECTED";
    if (tankOverflowing()) return "OVERFLOW WARNING";
    if (g_pressure < 25.0f) return "LOW PRESSURE";
    return "NORMAL";
}

float efficiencyPercent() {
    if (g_produced <= 0.01f) return 0.0f;
    return clampf((g_delivered / g_produced) * 100.0f, 0.0f, 100.0f);
}

void playPumpSound() {
    MessageBeep(MB_OK);
}

void playAlarmSound() {
    MessageBeep(MB_ICONERROR);
}

void playWarningSound() {
    MessageBeep(MB_ICONWARNING);
}

void setColor(Color c, float a = 1.0f) {
    glColor4f(c.r, c.g, c.b, a);
}

void rect(float x1, float y1, float x2, float y2, Color c) {
    setColor(c);
    glBegin(GL_QUADS);
    glVertex2f(x1, y1);
    glVertex2f(x2, y1);
    glVertex2f(x2, y2);
    glVertex2f(x1, y2);
    glEnd();
}

void outlineRect(float x1, float y1, float x2, float y2, Color c, float width = 1.0f) {
    setColor(c);
    glLineWidth(width);
    glBegin(GL_LINE_LOOP);
    glVertex2f(x1, y1);
    glVertex2f(x2, y1);
    glVertex2f(x2, y2);
    glVertex2f(x1, y2);
    glEnd();
    glLineWidth(1.0f);
}

void line2(float x1, float y1, float x2, float y2, Color c, float width = 1.0f) {
    setColor(c);
    glLineWidth(width);
    glBegin(GL_LINES);
    glVertex2f(x1, y1);
    glVertex2f(x2, y2);
    glEnd();
    glLineWidth(1.0f);
}

void circle(float cx, float cy, float r, Color c, int filled = 1, int pieces = 48) {
    setColor(c);
    glBegin(filled ? GL_TRIANGLE_FAN : GL_LINE_LOOP);
    if (filled) glVertex2f(cx, cy);
    for (int i = 0; i <= pieces; ++i) {
        float a = (float)i * 6.2831853f / (float)pieces;
        glVertex2f(cx + cosf(a) * r, cy + sinf(a) * r);
    }
    glEnd();
}

void ellipse(float cx, float cy, float rx, float ry, Color c, int filled = 1) {
    setColor(c);
    glBegin(filled ? GL_TRIANGLE_FAN : GL_LINE_LOOP);
    if (filled) glVertex2f(cx, cy);
    for (int i = 0; i <= 64; ++i) {
        float a = (float)i * 6.2831853f / 64.0f;
        glVertex2f(cx + cosf(a) * rx, cy + sinf(a) * ry);
    }
    glEnd();
}

void triangle(Vec2 a, Vec2 b, Vec2 c, Color col) {
    setColor(col);
    glBegin(GL_TRIANGLES);
    glVertex2f(a.x, a.y);
    glVertex2f(b.x, b.y);
    glVertex2f(c.x, c.y);
    glEnd();
}

void text(float x, float y, const char *s, Color c) {
    if (!g_fontBase) return;
    setColor(c);
    glRasterPos2f(x, y);
    glPushAttrib(GL_LIST_BIT);
    glListBase(g_fontBase);
    glCallLists((GLsizei)strlen(s), GL_UNSIGNED_BYTE, s);
    glPopAttrib();
}

void label(float x, float y, const char *s) {
    text(x, y, s, Color(0.07f, 0.10f, 0.13f));
}

void useProjection(float left, float right, float bottom, float top) {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(left, right, bottom, top, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void useFullProjection() {
    useProjection(0, WIDTH, HEIGHT, 0);
}

void useCameraProjection() {
    if (g_cameraMode == 1) {
        useProjection(0, 520, 500, 120);
    } else if (g_cameraMode == 2) {
        useProjection(335, 720, 450, 70);
    } else if (g_cameraMode == 3) {
        useProjection(620, 1090, 610, 190);
    } else {
        useFullProjection();
    }
}

void drawGradientSky() {
    glBegin(GL_QUADS);
    if (g_nightMode) glColor3f(0.02f, 0.04f, 0.11f);
    else glColor3f(0.48f, 0.76f, 0.94f);
    glVertex2f(0, 0);
    glVertex2f(WIDTH, 0);
    if (g_nightMode) glColor3f(0.08f, 0.12f, 0.23f);
    else glColor3f(0.86f, 0.94f, 0.98f);
    glVertex2f(WIDTH, 430);
    glVertex2f(0, 430);
    glEnd();

    if (g_nightMode) {
        circle(930, 78, 31, Color(0.92f, 0.94f, 0.86f));
        circle(943, 68, 31, Color(0.02f, 0.04f, 0.11f));
        for (int i = 0; i < 34; ++i) {
            float x = 38.0f + (float)((i * 73) % 1020);
            float y = 34.0f + (float)((i * 41) % 170);
            circle(x, y, 1.6f + (i % 3), Color(0.92f, 0.96f, 1.0f));
        }
    } else {
        circle(925, 80, 36, Color(1.0f, 0.88f, 0.38f));
        ellipse(170, 82, 58, 18, Color(1.0f, 1.0f, 1.0f), 1);
        ellipse(220, 72, 42, 15, Color(1.0f, 1.0f, 1.0f), 1);
        ellipse(720, 105, 70, 18, Color(1.0f, 1.0f, 1.0f), 1);
    }
}

void drawGround() {
    rect(0, 420, WIDTH, 602, g_nightMode ? Color(0.15f, 0.25f, 0.20f) : Color(0.44f, 0.67f, 0.34f));
    rect(0, 602, WIDTH, HEIGHT, Color(0.06f, 0.08f, 0.10f));

    for (int i = 0; i < 16; ++i) {
        float x = 35.0f + i * 70.0f;
        line2(x, 440, x + 28, 420, Color(0.34f, 0.55f, 0.25f), 2);
    }
}

void drawRiver() {
    rect(0, 390, WIDTH, 455, Color(0.12f, 0.44f, 0.73f));
    rect(0, 450, WIDTH, 467, Color(0.10f, 0.35f, 0.58f));

    for (int i = 0; i < 12; ++i) {
        float start = fmodf(g_time * 35.0f + i * 110.0f, WIDTH + 120.0f) - 120.0f;
        line2(start, 410 + (i % 3) * 13, start + 62, 407 + (i % 3) * 13,
              Color(0.72f, 0.91f, 1.0f), 2.0f);
    }
    text(34, 382, "RIVER / WATER SOURCE", Color(0.03f, 0.14f, 0.22f));
}

void drawPipe(Vec2 a, Vec2 b, int active, float width = 12.0f) {
    Color shadow(0.08f, 0.09f, 0.10f);
    Color pipe = active ? pressureColor() : Color(0.34f, 0.39f, 0.43f);
    if (g_leakOn && active) pipe = Color(0.85f, 0.17f, 0.12f);

    line2(a.x + 3, a.y + 4, b.x + 3, b.y + 4, shadow, width + 3);
    line2(a.x, a.y, b.x, b.y, pipe, width);
    line2(a.x, a.y - 2, b.x, b.y - 2, Color(0.64f, 0.82f, 0.95f), 2);
}

void drawFlowParticles(Vec2 a, Vec2 b, int active, int count) {
    if (!active) return;
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 1.0f) return;

    for (int i = 0; i < count; ++i) {
        float d = fmodf(g_flowOffset + i * (len / count), len) / len;
        float x = lerpf(a.x, b.x, d);
        float y = lerpf(a.y, b.y, d);
        circle(x, y, 4.2f, Color(0.65f, 0.95f, 1.0f));
    }
}

void drawValve(float x, float y, int open, const char *name) {
    circle(x, y, 17, open ? Color(0.15f, 0.72f, 0.28f) : Color(0.78f, 0.10f, 0.10f));
    line2(x - 11, y, x + 11, y, Color(1, 1, 1), 3);
    if (!open) line2(x - 8, y - 8, x + 8, y + 8, Color(1, 1, 1), 3);
    text(x - 13, y + 31, name, Color(0.05f, 0.08f, 0.10f));
}

void drawPump() {
    rect(210, 291, 315, 368, Color(0.58f, 0.62f, 0.65f));
    outlineRect(210, 291, 315, 368, Color(0.07f, 0.08f, 0.09f), 2);
    circle(262, 329, 28, pumpReady() ? Color(0.16f, 0.72f, 0.30f) : Color(0.78f, 0.11f, 0.10f));

    float fan = g_time * (pumpReady() ? 8.0f + g_pumpSpeed * 0.12f : 1.0f);
    for (int i = 0; i < 3; ++i) {
        float a = fan + i * 2.094395f;
        line2(262, 329, 262 + cosf(a) * 23, 329 + sinf(a) * 23, Color(0.96f, 0.96f, 0.96f), 4);
    }
    text(219, 389, g_pumpOn ? "PUMP ON" : "PUMP OFF", Color(0.03f, 0.08f, 0.10f));
    text(218, 407, "intake station", Color(0.14f, 0.20f, 0.23f));
}

void drawWaterSourceTank() {
    rect(54, 248, 152, 382, Color(0.56f, 0.63f, 0.66f));
    outlineRect(54, 248, 152, 382, Color(0.07f, 0.08f, 0.09f), 2);
    float top = 376.0f - (g_sourceLevel / 100.0f) * 118.0f;
    rect(62, top, 144, 376, Color(0.05f, 0.52f, 0.90f));
    ellipse(103, top, 41, 7, Color(0.60f, 0.90f, 1.0f));
    text(61, 224, "RAW WATER", Color(0.04f, 0.09f, 0.11f));
    text(67, 240, "INTAKE WELL", Color(0.04f, 0.09f, 0.11f));
}

void drawStorageTank() {
    float x = 462;
    float y = 126;
    float w = 128;
    float h = 218;
    rect(x, y + 17, x + w, y + h - 17, Color(0.72f, 0.76f, 0.78f));
    ellipse(x + w / 2, y + 17, w / 2, 17, Color(0.83f, 0.86f, 0.87f));
    ellipse(x + w / 2, y + h - 17, w / 2, 17, Color(0.55f, 0.60f, 0.62f));
    outlineRect(x, y + 17, x + w, y + h - 17, Color(0.08f, 0.09f, 0.10f), 2);

    float fillTop = y + h - 22 - (g_tankLevel / 100.0f) * (h - 44);
    rect(x + 10, fillTop, x + w - 10, y + h - 20, Color(0.04f, 0.48f, 0.86f));
    ellipse(x + w / 2, fillTop, w / 2 - 10, 12, Color(0.63f, 0.91f, 1.0f));

    line2(x + 20, y + h, x + 20, 430, Color(0.18f, 0.20f, 0.21f), 8);
    line2(x + w - 20, y + h, x + w - 20, 430, Color(0.18f, 0.20f, 0.21f), 8);
    text(x + 14, y - 18, "ELEVATED STORAGE TANK", Color(0.04f, 0.08f, 0.10f));

    if (tankOverflowing()) {
        for (int i = 0; i < 9; ++i) {
            float ox = x + 12.0f + i * 13.0f;
            float oy = y + 8.0f + fmodf(g_time * 85.0f + i * 15.0f, 62.0f);
            line2(ox, y + 18, ox - 10 + (i % 3) * 10, oy + 22, Color(0.48f, 0.86f, 1.0f), 3);
            circle(ox - 6 + (i % 4) * 4, oy + 25, 3.0f, Color(0.68f, 0.92f, 1.0f));
        }
        text(x + 26, y + h + 22, "OVERFLOW", Color(0.90f, 0.26f, 0.06f));
    }
}

void drawHouse(int i, float x, float y) {
    int active = g_houseOn[i] && tankCanSupply();
    rect(x + 4, y + 5, x + 84, y + 77, Color(0.17f, 0.21f, 0.20f));
    rect(x, y, x + 80, y + 72, g_houseOn[i] ? Color(0.83f, 0.78f, 0.66f) : Color(0.46f, 0.48f, 0.48f));
    triangle(Vec2(x - 10, y), Vec2(x + 40, y - 40), Vec2(x + 90, y), Color(0.58f, 0.14f, 0.10f));
    Color windowColor = active || g_nightMode ? Color(1.0f, 0.86f, 0.30f) : Color(0.38f, 0.58f, 0.72f);
    rect(x + 13, y + 20, x + 31, y + 38, windowColor);
    rect(x + 49, y + 20, x + 67, y + 38, windowColor);
    rect(x + 34, y + 42, x + 48, y + 72, Color(0.37f, 0.22f, 0.11f));
    outlineRect(x, y, x + 80, y + 72, Color(0.05f, 0.07f, 0.08f), 2);

    char buf[32];
    sprintf(buf, "H%d %s", i + 1, g_houseOn[i] ? "SUPPLY" : "OFF");
    text(x + 3, y + 95, buf, g_houseOn[i] ? Color(0.02f, 0.14f, 0.07f) : Color(0.55f, 0.06f, 0.05f));
}

void drawNetwork() {
    Segment s[9] = {
        {Vec2(152, 328), Vec2(210, 328), pumpReady()},
        {Vec2(315, 328), Vec2(462, 328), pumpReady()},
        {Vec2(590, 245), Vec2(690, 245), tankCanSupply()},
        {Vec2(690, 245), Vec2(690, 495), tankCanSupply()},
        {Vec2(690, 495), Vec2(1010, 495), tankCanSupply()},
        {Vec2(730, 495), Vec2(730, 530), g_houseOn[0] && tankCanSupply()},
        {Vec2(805, 495), Vec2(805, 530), g_houseOn[1] && tankCanSupply()},
        {Vec2(880, 495), Vec2(880, 530), g_houseOn[2] && tankCanSupply()},
        {Vec2(955, 495), Vec2(955, 530), g_houseOn[3] && tankCanSupply()}
    };
    for (int i = 0; i < 9; ++i) drawPipe(s[i].a, s[i].b, s[i].active, i < 5 ? 13 : 8);
    drawPipe(Vec2(1030, 495), Vec2(1030, 530), g_houseOn[4] && tankCanSupply(), 8);
    drawPipe(Vec2(462, 328), Vec2(462, 245), pumpReady(), 13);

    for (int i = 0; i < 9; ++i) drawFlowParticles(s[i].a, s[i].b, s[i].active, i < 5 ? 3 : 1);
    drawFlowParticles(Vec2(1030, 495), Vec2(1030, 530), g_houseOn[4] && tankCanSupply(), 1);
    drawFlowParticles(Vec2(315, 328), Vec2(462, 328), pumpReady(), 4);

    drawValve(360, 328, g_intakeValve, "F");
    drawValve(642, 245, g_supplyValve, "D");

    if (g_leakOn) {
        line2(394, 328, 410, 372, Color(0.90f, 0.06f, 0.05f), 4);
        line2(412, 328, 435, 380, Color(0.90f, 0.06f, 0.05f), 4);
        for (int i = 0; i < 5; ++i) {
            float dropY = 365 + fmodf(g_time * 80 + i * 18, 60);
            circle(405 + i * 8, dropY, 4, Color(0.52f, 0.88f, 1.0f));
        }
        text(377, 306, "LEAK DETECTED", Color(0.75f, 0.02f, 0.02f));
    }
}

void drawGauge(float x, float y, float value, const char *title, const char *unit, Color bar) {
    rect(x, y, x + 178, y + 56, Color(0.12f, 0.15f, 0.18f));
    outlineRect(x, y, x + 178, y + 56, Color(0.72f, 0.78f, 0.82f));
    text(x + 10, y + 17, title, Color(0.82f, 0.88f, 0.90f));
    rect(x + 10, y + 32, x + 132, y + 43, Color(0.27f, 0.31f, 0.34f));
    rect(x + 10, y + 32, x + 10 + clampf(value, 0, 100) * 1.22f, y + 43, bar);

    char buf[32];
    sprintf(buf, "%.0f%s", value, unit);
    text(x + 139, y + 42, buf, Color(1, 1, 1));
}

void plotHistoryLine(float x, float y, float w, float h, float values[], Color c) {
    if (g_historyCount < 2) return;
    setColor(c);
    glLineWidth(2.0f);
    glBegin(GL_LINE_STRIP);
    for (int i = 0; i < g_historyCount; ++i) {
        int idx = (g_historyIndex - g_historyCount + i + HISTORY_SIZE) % HISTORY_SIZE;
        float px = x + ((float)i / (float)(HISTORY_SIZE - 1)) * w;
        float py = y + h - clampf(values[idx], 0.0f, 100.0f) * (h / 100.0f);
        glVertex2f(px, py);
    }
    glEnd();
    glLineWidth(1.0f);
}

void drawHistoryGraph() {
    float x = 870;
    float y = 70;
    float w = 205;
    float h = 118;
    rect(x, y, x + w, y + h, Color(0.08f, 0.11f, 0.14f));
    outlineRect(x, y, x + w, y + h, Color(0.64f, 0.72f, 0.76f));
    text(x + 10, y + 20, "REAL-TIME STATISTICS", Color(0.84f, 0.93f, 1.0f));
    line2(x + 10, y + 48, x + w - 10, y + 48, Color(0.22f, 0.27f, 0.31f));
    line2(x + 10, y + 84, x + w - 10, y + 84, Color(0.22f, 0.27f, 0.31f));
    plotHistoryLine(x + 10, y + 34, w - 20, h - 48, g_historyTank, Color(0.08f, 0.66f, 1.0f));
    plotHistoryLine(x + 10, y + 34, w - 20, h - 48, g_historyPressure, Color(0.20f, 0.90f, 0.35f));
    plotHistoryLine(x + 10, y + 34, w - 20, h - 48, g_historyFlow, Color(1.0f, 0.78f, 0.18f));
    plotHistoryLine(x + 10, y + 34, w - 20, h - 48, g_historyPump, Color(0.95f, 0.32f, 0.32f));
    text(x + 10, y + h - 9, "Tank Pressure Flow Pump", Color(0.86f, 0.89f, 0.92f));
}

void drawSummaryDashboard() {
    float x = 870;
    float y = 205;
    float w = 205;
    float h = 130;
    char buf[96];

    rect(x, y, x + w, y + h, Color(0.08f, 0.11f, 0.14f));
    outlineRect(x, y, x + w, y + h, Color(0.64f, 0.72f, 0.76f));
    text(x + 10, y + 20, "SYSTEM SUMMARY", Color(0.84f, 0.93f, 1.0f));

    sprintf(buf, "Water Produced : %.1f kL", g_produced);
    text(x + 10, y + 43, buf, Color(0.88f, 0.92f, 0.95f));
    sprintf(buf, "Water Delivered: %.1f kL", g_delivered);
    text(x + 10, y + 63, buf, Color(0.88f, 0.92f, 0.95f));
    sprintf(buf, "Water Lost     : %.1f kL", g_lost + g_overflow);
    text(x + 10, y + 83, buf, Color(0.95f, 0.72f, 0.38f));
    sprintf(buf, "Efficiency     : %.1f%%", efficiencyPercent());
    text(x + 10, y + 103, buf, Color(0.35f, 0.95f, 0.55f));
    sprintf(buf, "Energy Used    : %.1f kWh", g_energy);
    text(x + 10, y + 123, buf, Color(0.88f, 0.92f, 0.95f));
}

void drawHelpOverlay() {
    if (!g_showHelp) return;

    float x = 315;
    float y = 95;
    float w = 470;
    float h = 385;
    rect(x, y, x + w, y + h, Color(0.05f, 0.07f, 0.09f));
    outlineRect(x, y, x + w, y + h, Color(0.78f, 0.88f, 0.94f), 2);
    text(x + 26, y + 34, "CONTROL PANEL / HELP MENU", Color(0.86f, 0.95f, 1.0f));
    text(x + 26, y + 72, "Controls:", Color(1.0f, 0.86f, 0.42f));
    text(x + 42, y + 102, "P   - Pump ON/OFF", Color(0.90f, 0.93f, 0.95f));
    text(x + 42, y + 130, "L   - Toggle Leak", Color(0.90f, 0.93f, 0.95f));
    text(x + 42, y + 158, "1-5 - Active Houses", Color(0.90f, 0.93f, 0.95f));
    text(x + 42, y + 186, "N   - Night Mode", Color(0.90f, 0.93f, 0.95f));
    text(x + 42, y + 214, "M   - Morning Mode", Color(0.90f, 0.93f, 0.95f));
    text(x + 42, y + 242, "R   - Refill River", Color(0.90f, 0.93f, 0.95f));
    text(x + 42, y + 270, "C   - Reset System", Color(0.90f, 0.93f, 0.95f));
    text(x + 42, y + 298, "F1  - Full System View", Color(0.90f, 0.93f, 0.95f));
    text(x + 42, y + 326, "F2/F3/F4 - Intake/Tank/Consumers", Color(0.90f, 0.93f, 0.95f));
    text(x + 42, y + 354, "ESC - Exit", Color(0.90f, 0.93f, 0.95f));
}

void drawTitleScreen() {
    glClearColor(0.04f, 0.07f, 0.10f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    useFullProjection();

    drawGradientSky();
    rect(0, 420, WIDTH, HEIGHT, Color(0.05f, 0.08f, 0.10f));
    text(235, 230, "OpenGL Real-Time Water Distribution Simulation", Color(0.86f, 0.95f, 1.0f));
    text(465, 300, "Developed By:", Color(1.0f, 0.86f, 0.45f));
    text(490, 330, "Pritha Moni Kar", Color(0.92f, 0.96f, 1.0f));
    text(455, 405, "Press ENTER to Start", Color(0.35f, 0.95f, 0.55f));
    SwapBuffers(g_hdc);
}

void drawMonitoringPanel() {
    rect(0, 602, WIDTH, HEIGHT, Color(0.06f, 0.08f, 0.10f));
    text(22, 627, "REAL TIME MONITORING", Color(0.80f, 0.92f, 1.0f));
    drawGauge(22, 645, g_sourceLevel, "River intake", "%", Color(0.05f, 0.48f, 0.86f));
    drawGauge(218, 645, g_tankLevel, "Tank level", "%", Color(0.05f, 0.60f, 0.90f));
    drawGauge(414, 645, g_pressure, "Pressure", " psi", pressureColor());
    drawGauge(610, 645, g_flowRate, "Flow rate", " L/s", Color(0.16f, 0.70f, 0.95f));
    drawGauge(806, 645, g_pumpSpeed, "Pump speed", "%", Color(0.95f, 0.68f, 0.16f));

    char buf[160];
    sprintf(buf, "H help  F1-F4 views  P pump  L leak  1-5 demand  M/N day-night  R refill  C reset  ESC exit");
    text(22, 707, buf, Color(0.87f, 0.90f, 0.92f));

    sprintf(buf, "Status: %s", scadaStatus());
    text(455, 627, buf, scadaColor());

    sprintf(buf, "Delivered %.1f kL   Lost %.1f kL   Overflow %.1f kL   Energy %.1f kWh   Demand %d houses",
            g_delivered, g_lost, g_overflow, g_energy, openHouseCount());
    text(650, 627, buf, Color(0.86f, 0.92f, 0.95f));

    if (tankEmpty())
        text(455, 641, "TANK EMPTY - WATER SUPPLY INTERRUPTED", Color(1.0f, 0.18f, 0.14f));
    else if (tankOverflowing())
        text(455, 641, "ALARM: storage tank overflow", Color(1.0f, 0.55f, 0.12f));
    else if (g_sourceLevel < 8)
        text(455, 641, "ALARM: river intake is too low", Color(1.0f, 0.24f, 0.18f));
    else if (g_tankLevel < 15)
        text(455, 641, "ALARM: storage tank low", Color(1.0f, 0.78f, 0.18f));
    else if (g_leakOn)
        text(455, 641, "ALARM: pressure loss from leakage", Color(1.0f, 0.24f, 0.18f));
    else
        text(455, 641, "System stable: live simulation running", Color(0.38f, 0.95f, 0.48f));
}

void drawScene() {
    if (!g_started) {
        drawTitleScreen();
        return;
    }

    if (g_nightMode) glClearColor(0.02f, 0.04f, 0.08f, 1.0f);
    else glClearColor(0.78f, 0.90f, 0.96f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    useCameraProjection();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    drawGradientSky();
    drawRiver();
    drawGround();
    drawWaterSourceTank();
    drawPump();
    drawStorageTank();
    drawNetwork();

    for (int i = 0; i < HOUSE_COUNT; ++i) {
        drawHouse(i, 692.0f + i * 75.0f, 530.0f);
    }

    rect(620, 160, 850, 205, Color(0.13f, 0.18f, 0.22f));
    outlineRect(620, 160, 850, 205, Color(0.74f, 0.82f, 0.86f));
    text(636, 186, "SCADA CONTROL NODE", Color(0.85f, 0.94f, 1.0f));
    circle(817, 182, 10, scadaColor());

    useFullProjection();
    drawHistoryGraph();
    drawSummaryDashboard();
    drawMonitoringPanel();
    drawHelpOverlay();
    SwapBuffers(g_hdc);
}

void resetSimulation() {
    g_sourceLevel = 86.0f;
    g_tankLevel = 48.0f;
    g_pressure = 42.0f;
    g_flowRate = 0.0f;
    g_pumpSpeed = 65.0f;
    g_produced = 0.0f;
    g_delivered = 0.0f;
    g_lost = 0.0f;
    g_energy = 0.0f;
    g_overflow = 0.0f;
    g_historyTimer = 0.0f;
    g_historyIndex = 0;
    g_historyCount = 0;
    g_pumpOn = 1;
    g_intakeValve = 1;
    g_supplyValve = 1;
    g_leakOn = 0;
    g_nightMode = 0;
    g_showHelp = 0;
    g_cameraMode = 0;
    g_emptyAlarmPlayed = 0;
    setHouseDemand(5);
}

void updateSimulation(float dt) {
    g_time += dt;

    int houses = openHouseCount();
    float inflow = pumpReady() ? (8.0f + g_pumpSpeed * 0.22f) : 0.0f;
    float demand = tankCanSupply() ? houses * 4.8f : 0.0f;
    float leak = g_leakOn && pumpReady() ? 5.0f + g_pumpSpeed * 0.07f : 0.0f;
    float beforeTank = g_tankLevel;

    g_sourceLevel -= (inflow + leak * 0.65f) * dt * 0.045f;
    g_tankLevel += inflow * dt * 0.050f;
    g_tankLevel -= demand * dt * 0.052f;
    g_tankLevel -= leak * dt * 0.028f;

    if (g_tankLevel > 100.0f) {
        g_overflow += (g_tankLevel - 100.0f) * 0.09f;
        g_tankLevel = 100.0f;
    }
    if (g_tankLevel < 0.0f) g_tankLevel = 0.0f;
    if (g_sourceLevel < 0.0f) g_sourceLevel = 0.0f;
    if (g_sourceLevel > 100.0f) g_sourceLevel = 100.0f;

    float targetPressure = 8.0f + (g_tankLevel * 0.48f) + (pumpReady() ? g_pumpSpeed * 0.32f : 0.0f) - houses * 5.0f - leak * 2.6f;
    if (!g_supplyValve) targetPressure *= 0.35f;
    if (tankEmpty()) targetPressure = 0.0f;
    g_pressure = lerpf(g_pressure, clampf(targetPressure, 0.0f, 100.0f), dt * 3.0f);
    if (tankEmpty()) g_pressure = 0.0f;

    g_flowRate = clampf(demand + inflow * 0.28f - leak * 0.4f, 0.0f, 100.0f);
    if (tankEmpty()) g_flowRate = 0.0f;
    g_flowOffset += dt * (45.0f + g_flowRate * 2.2f);
    if (g_flowOffset > 10000.0f) g_flowOffset = 0.0f;

    g_delivered += demand * dt * 0.012f;
    g_produced += inflow * dt * 0.012f;
    g_lost += leak * dt * 0.010f;
    if (pumpReady()) g_energy += (g_pumpSpeed / 100.0f) * (1.0f + houses * 0.08f) * dt * 0.08f;

    if (beforeTank < 100.0f && g_tankLevel >= 100.0f && pumpReady()) {
        g_overflow += dt * 0.04f;
    }

    if (tankEmpty() && !g_emptyAlarmPlayed) {
        playWarningSound();
        g_emptyAlarmPlayed = 1;
    } else if (!tankEmpty()) {
        g_emptyAlarmPlayed = 0;
    }

    g_historyTimer += dt;
    if (g_historyTimer >= 0.18f) {
        g_historyTimer = 0.0f;
        g_historyTank[g_historyIndex] = g_tankLevel;
        g_historyPressure[g_historyIndex] = g_pressure;
        g_historyFlow[g_historyIndex] = g_flowRate;
        g_historyPump[g_historyIndex] = g_pumpSpeed;
        g_historyIndex = (g_historyIndex + 1) % HISTORY_SIZE;
        if (g_historyCount < HISTORY_SIZE) ++g_historyCount;
    }
}

void resizeGL(int w, int h) {
    if (h <= 0) h = 1;
    glViewport(0, 0, w, h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, WIDTH, HEIGHT, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

void buildFont() {
    HFONT font = CreateFontA(16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                            ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                            ANTIALIASED_QUALITY, FF_DONTCARE | DEFAULT_PITCH, "Consolas");
    HFONT oldFont = (HFONT)SelectObject(g_hdc, font);
    g_fontBase = glGenLists(256);
    if (g_fontBase) {
        wglUseFontBitmapsA(g_hdc, 0, 256, g_fontBase);
    }
    SelectObject(g_hdc, oldFont);
    DeleteObject(font);
}

int setupGL() {
    PIXELFORMATDESCRIPTOR pfd;
    ZeroMemory(&pfd, sizeof(pfd));
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 16;
    pfd.iLayerType = PFD_MAIN_PLANE;

    g_hdc = GetDC(g_hwnd);
    int pf = ChoosePixelFormat(g_hdc, &pfd);
    if (!pf || !SetPixelFormat(g_hdc, pf, &pfd)) {
        MessageBoxA(g_hwnd, "Could not set an OpenGL pixel format.", "OpenGL Error", MB_OK | MB_ICONERROR);
        return 0;
    }

    g_hrc = wglCreateContext(g_hdc);
    if (!g_hrc || !wglMakeCurrent(g_hdc, g_hrc)) {
        MessageBoxA(g_hwnd, "Could not create an OpenGL rendering context.", "OpenGL Error", MB_OK | MB_ICONERROR);
        return 0;
    }

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    buildFont();
    resizeGL(WIDTH, HEIGHT);
    return 1;
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE:
    case WM_DESTROY:
        g_running = false;
        PostQuitMessage(0);
        return 0;
    case WM_SIZE:
        resizeGL(LOWORD(lp), HIWORD(lp));
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            g_running = false;
            PostQuitMessage(0);
        } else if (!g_started && wp == VK_RETURN) {
            g_started = 1;
        } else if (!g_started) {
            return 0;
        } else if (wp == 'H') {
            g_showHelp = !g_showHelp;
        } else if (wp == VK_F1) {
            g_cameraMode = 0;
        } else if (wp == VK_F2) {
            g_cameraMode = 1;
        } else if (wp == VK_F3) {
            g_cameraMode = 2;
        } else if (wp == VK_F4) {
            g_cameraMode = 3;
        } else if (wp == 'P') {
            g_pumpOn = !g_pumpOn;
            if (g_pumpOn) playPumpSound();
        } else if (wp == 'F') {
            g_intakeValve = !g_intakeValve;
        } else if (wp == 'D') {
            g_supplyValve = !g_supplyValve;
        } else if (wp == 'L') {
            g_leakOn = !g_leakOn;
            if (g_leakOn) playAlarmSound();
        } else if (wp == 'M') {
            g_nightMode = 0;
        } else if (wp == 'N') {
            g_nightMode = 1;
        } else if (wp == 'R') {
            g_sourceLevel = 100.0f;
        } else if (wp == 'C') {
            resetSimulation();
        } else if (wp == VK_OEM_PLUS || wp == VK_ADD) {
            g_pumpSpeed = clampf(g_pumpSpeed + 5.0f, 0.0f, 100.0f);
        } else if (wp == VK_OEM_MINUS || wp == VK_SUBTRACT) {
            g_pumpSpeed = clampf(g_pumpSpeed - 5.0f, 0.0f, 100.0f);
        } else if (wp >= '1' && wp <= '5') {
            setHouseDemand((int)(wp - '0'));
        }
        return 0;
    }
    return DefWindowProc(hwnd, msg, wp, lp);
}

int runApplication(HINSTANCE hInst) {
    WNDCLASSA wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(0, IDC_ARROW);
    wc.lpszClassName = "OpenGLWaterDistribution";
    if (!RegisterClassA(&wc)) {
        MessageBoxA(0, "Could not register the application window class.", "Startup Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r = {0, 0, WIDTH, HEIGHT};
    AdjustWindowRect(&r, style, FALSE);
    g_hwnd = CreateWindowA("OpenGLWaterDistribution",
                           "OpenGL Real-Time Water Distribution Simulation",
                           style, 90, 40, r.right - r.left, r.bottom - r.top,
                           0, 0, hInst, 0);
    if (!g_hwnd) {
        MessageBoxA(0, "Could not create the application window.", "Startup Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    ShowWindow(g_hwnd, SW_SHOW);
    if (!setupGL()) {
        return 1;
    }

    LARGE_INTEGER freq;
    LARGE_INTEGER last;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&last);

    MSG msg;
    while (g_running) {
        while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }

        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        float dt = (float)(now.QuadPart - last.QuadPart) / (float)freq.QuadPart;
        last = now;
        if (dt > 0.05f) dt = 0.05f;

        if (g_started) updateSimulation(dt);
        drawScene();
        Sleep(10);
    }

    if (g_fontBase) glDeleteLists(g_fontBase, 256);
    wglMakeCurrent(0, 0);
    if (g_hrc) wglDeleteContext(g_hrc);
    if (g_hdc) ReleaseDC(g_hwnd, g_hdc);
    return 0;
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    return runApplication(hInst);
}

int main() {
    return runApplication(GetModuleHandleA(0));
}
