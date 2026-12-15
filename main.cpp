// Cargo Crane - Computer Graphics project (C++ / OpenGL / GLUT)
// Build as x86 (Win32) because glut32.lib is 32-bit.
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <math.h>
#include <gl/gl.h>
#include "glut.h"
#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "glu32.lib")
#pragma comment(lib, "glut32.lib")

// ---------- constants (world is 800 x 600) ----------
const float BOX = 40, GROUND = 80, BED_TOP = 130, BED_LEFT = 520, PIVOT_Y = 500;
const float DEG = 57.2958f;               // radians -> degrees
const int MAX_BOXES = 6, MAX_DROPS = 3;
enum { RESTING, CARRIED, FALLING };       // box states
enum { PLAYING, LEVEL_DONE, GAME_OVER, WIN };

// ---------- level data (index 0 = level 1) ----------
const int levelBoxes[3] = { 4, 5, 6 };
const int levelTime[3] = { 90, 100, 110 };
const float levelWind[3] = { 0.0f, 0.03f, 0.06f };
const int levelWeight[3][MAX_BOXES] = { { 1,1,2,2 },{ 1,2,2,3,1 },{ 2,2,3,3,1,3 } };
const float boxColor[MAX_BOXES][3] = {
    { 0.25f,0.55f,0.95f },{ 0.2f,0.75f,0.4f },{ 0.98f,0.78f,0.2f },
    { 0.95f,0.45f,0.75f },{ 0.9f,0.25f,0.25f },{ 0.6f,0.4f,0.85f } };

// ---------- game variables ----------
float boxX[MAX_BOXES], boxY[MAX_BOXES];   // boxX = centre, boxY = bottom
int boxState[MAX_BOXES];
bool delivered[MAX_BOXES];
float trolleyX, targetX, trolleySpeed, cableLen;
float angle, angleSpeed;                  // cable swing (radians)
float landY, fallSpeed, lightAngle = 0, cloudX = 0;
int carried, falling;                     // box index, or -1
bool fellOff, hardDrop, gentle, paused = false;
int level, boxCount, timeLeft, drops, doneCount, gentleCount;
int score = 0, bestScore = 0, gameState, frameCount = 0;
time_t lastSecond;

// ---------- setup of a level ----------
void LoadLevel(int n) {
    level = n;
    boxCount = levelBoxes[n];
    timeLeft = levelTime[n];
    for (int i = 0; i < boxCount; i++) {
        boxX[i] = 110.0f + i * 60;
        boxY[i] = GROUND;
        boxState[i] = RESTING;
        delivered[i] = false;
    }
    trolleyX = targetX = 400;
    trolleySpeed = angle = angleSpeed = 0;
    cableLen = 150;
    carried = falling = -1;
    drops = doneCount = gentleCount = 0;
    gameState = PLAYING;
    paused = false;
    lastSecond = time(0);
}

void NewGame(int n) { score = 0; LoadLevel(n); }

// ---------- helper functions ----------
float HookX() { return trolleyX + cableLen * sin(angle); }
float HookY() { return PIVOT_Y - cableLen * cos(angle); }
float BaseY(float x) { return x >= BED_LEFT ? BED_TOP : GROUND; }

// highest surface under x; 'reach' is how close a box must be to count
float SurfaceY(float x, float reach) {
    float top = BaseY(x + reach - 20);
    if (x > 692) top = 170;               // truck cabin
    for (int i = 0; i < boxCount; i++)
        if (boxState[i] == RESTING && fabs(x - boxX[i]) < reach && boxY[i] + BOX > top)
            top = boxY[i] + BOX;
    return top;
}

bool HasBoxOnTop(int b) {
    for (int i = 0; i < boxCount; i++)
        if (boxState[i] == RESTING && boxY[i] > boxY[b] && fabs(boxX[i] - boxX[b]) < BOX)
            return true;
    return false;
}

// nearest empty place for a box that fell off a stack
float FreeSpot(float x) {
    for (int d = 0; d < 700; d += 2)
        for (int side = -1; side <= 1; side += 2) {
            float c = x + side * d;
            bool ok = (c >= 100 && c <= BED_LEFT - 20) || (c >= BED_LEFT + 20 && c <= 690);
            for (int i = 0; i < boxCount && ok; i++)
                if (boxState[i] == RESTING && fabs(c - boxX[i]) < BOX) ok = false;
            if (ok) return c;
        }
    return x;
}

void EndGame(int result) {
    gameState = result;
    if (score > bestScore) bestScore = score;
}

// ---------- grab and release ----------
void GrabBox() {
    for (int i = 0; i < boxCount; i++)
        if (boxState[i] == RESTING && !delivered[i] && !HasBoxOnTop(i) &&
            fabs(HookX() - boxX[i]) < 22 && fabs(HookY() - (boxY[i] + BOX)) < 12) {
            carried = i;
            boxState[i] = CARRIED;
            return;
        }
}

void ReleaseBox() {
    int b = carried, under = -1;
    float x = HookX();
    // keep the box fully on the truck or fully on the ground
    if (x >= BED_LEFT) { if (x < BED_LEFT + 20) x = BED_LEFT + 20; if (x > 690) x = 690; }
    else { if (x > BED_LEFT - 20) x = BED_LEFT - 20; if (x < 100) x = 100; }

    // find the highest (then nearest) box below
    for (int i = 0; i < boxCount; i++) {
        if (boxState[i] != RESTING || fabs(x - boxX[i]) >= BOX) continue;
        if (under < 0 || boxY[i] > boxY[under] ||
            (boxY[i] == boxY[under] && fabs(x - boxX[i]) < fabs(x - boxX[under])))
            under = i;
    }
    float startY = HookY() - BOX;
    fellOff = false;
    landY = BaseY(x);
    if (under >= 0) {
        // falls off if more than half hangs out, or the stack is already 2 high
        if (fabs(x - boxX[under]) > BOX / 2 || boxY[under] > BaseY(boxX[under])) {
            fellOff = true;
            x = FreeSpot(x);
            landY = BaseY(x);
        }
        else landY = boxY[under] + BOX;
    }
    hardDrop = startY - landY > 80;
    gentle = !fellOff && startY - landY < 15 && fabs(angle) < 0.1f;
    boxX[b] = x;
    boxY[b] = startY;
    boxState[b] = FALLING;
    falling = b;
    carried = -1;
    fallSpeed = 0;
}

void LandBox() {
    int b = falling;
    boxY[b] = landY;
    boxState[b] = RESTING;
    falling = -1;
    if (fellOff || hardDrop) {            // penalty
        drops++;
        score -= 50;
        if (score < 0) score = 0;
    }
    if (boxX[b] >= BED_LEFT) {            // delivered to the truck
        delivered[b] = true;
        doneCount++;
        score += 100;
        if (gentle) { score += 50; gentleCount++; }
    }
    if (drops >= MAX_DROPS) EndGame(GAME_OVER);
    else if (doneCount == boxCount) {
        score += timeLeft * 2;            // time bonus
        EndGame(level == 2 ? WIN : LEVEL_DONE);
    }
}

// ---------- game logic, once per frame ----------
void UpdateGame() {
    if (paused) { lastSecond = time(0); return; }
    frameCount++;
    lightAngle += 8;
    cloudX += 0.4f;
    if (cloudX > 900) cloudX = 0;
    if (gameState != PLAYING) return;

    if (time(0) != lastSecond) {          // one second passed
        lastSecond = time(0);
        if (--timeLeft <= 0) { timeLeft = 0; EndGame(GAME_OVER); return; }
    }

    // trolley: heavier box = slower; speed changes gradually
    int weight = carried >= 0 ? levelWeight[level][carried] : 1;
    float maxSpeed = 6.0f / (1.0f + 0.4f * (weight - 1));
    float wanted = (targetX - trolleyX) * 0.15f;
    if (wanted > maxSpeed) wanted = maxSpeed;
    if (wanted < -maxSpeed) wanted = -maxSpeed;
    float oldSpeed = trolleySpeed;
    trolleySpeed += (wanted - trolleySpeed) * 0.2f;
    trolleyX += trolleySpeed;

    // pendulum: gravity + trolley acceleration + wind - damping
    float wind = 0;                        // wind pushes only a carried box
    if (carried >= 0) wind = levelWind[level] * (0.6f + 0.4f * sin(frameCount * 0.02f)) / weight;
    float accel = trolleySpeed - oldSpeed;
    angleSpeed += (-0.5f * sin(angle) + (wind - accel) * cos(angle)) / cableLen;
    angleSpeed *= 0.98f;
    angle += angleSpeed;

    // the hook or carried box can never go inside another object
    float minY = carried >= 0 ? SurfaceY(HookX(), BOX) + BOX : SurfaceY(HookX(), 22);
    if (HookY() < minY) cableLen = (PIVOT_Y - minY) / cos(angle);

    if (falling >= 0) {
        fallSpeed += 0.6f;
        boxY[falling] -= fallSpeed;
        if (boxY[falling] <= landY) LandBox();
    }
}

// ---------- drawing ----------
void DrawRect(float x, float y, float w, float h) {
    glBegin(GL_QUADS);
    glVertex3f(x, y, 0);
    glVertex3f(x + w, y, 0);
    glVertex3f(x + w, y + h, 0);
    glVertex3f(x, y + h, 0);
    glEnd();
}

// unit circle made of triangles, then moved and scaled
void DrawCircle(float x, float y, float r) {
    glPushMatrix();
    glTranslatef(x, y, 0);
    glScalef(r, r, 1);
    glBegin(GL_TRIANGLES);
    for (int i = 0; i < 30; i++) {
        float a = i * 6.2832f / 30, b = (i + 1) * 6.2832f / 30;
        glVertex3f(0, 0, 0);
        glVertex3f(cos(a), sin(a), 0);
        glVertex3f(cos(b), sin(b), 0);
    }
    glEnd();
    glPopMatrix();
}

void DrawText(float x, float y, const char* text) {
    glRasterPos2f(x, y);
    for (int i = 0; text[i] != '\0'; i++)
        glutBitmapCharacter(GLUT_BITMAP_HELVETICA_18, text[i]);
}

void DrawBackground() {
    glColor3f(1, 1, 1);
    for (int i = 0; i < 2; i++) {         // two drifting clouds
        float x = fmod(cloudX + i * 450, 900.0f) - 50, y = 420.0f - i * 90;
        DrawCircle(x, y, 22);
        DrawCircle(x + 25, y + 10, 28);
        DrawCircle(x + 52, y, 20);
    }
    glColor3f(0.42f, 0.43f, 0.47f);
    DrawRect(0, 0, 800, GROUND);
    glColor3f(1, 1, 1);                   // road marks
    for (int x = 20; x < 800; x += 90) DrawRect((float)x, 38, 40, 5);
}

void DrawCrane() {
    glColor3f(0.92f, 0.68f, 0.05f);
    DrawRect(40, GROUND, 20, 440);
    DrawRect(740, GROUND, 20, 440);
    DrawRect(25, 520, 750, 20);
    glColor3f(0.25f, 0.27f, 0.32f);       // trolley
    DrawRect(trolleyX - 28, 498, 56, 22);

    glPushMatrix();                       // spinning warning light
    glTranslatef(758, 556, 0);
    glRotatef(lightAngle, 0, 0, 1);
    glColor3f(1, 0.85f, 0.3f);
    glBegin(GL_TRIANGLES);
    glVertex3f(0, 0, 0); glVertex3f(34, 9, 0);   glVertex3f(34, -9, 0);
    glVertex3f(0, 0, 0); glVertex3f(-34, -9, 0); glVertex3f(-34, 9, 0);
    glEnd();
    glColor3f(1, 0.5f, 0);
    DrawCircle(0, 0, 13);
    glPopMatrix();
}

void DrawCableAndHook() {
    glPushMatrix();
    glTranslatef(trolleyX, PIVOT_Y, 0);
    glRotatef(angle * DEG, 0, 0, 1);      // swing around the trolley
    glColor3f(0.1f, 0.1f, 0.1f);
    glBegin(GL_LINES);
    glVertex3f(0, 0, 0);
    glVertex3f(0, -cableLen, 0);
    glEnd();
    DrawRect(-8, -cableLen, 16, 6);       // hook
    glPopMatrix();
}

void DrawTruck() {
    glColor3f(0.15f, 0.15f, 0.18f);
    DrawRect(BED_LEFT, BED_TOP - 14, 190, 14);          // bed
    glColor3f(0.85f, 0.3f, 0.2f);
    DrawRect(712, 112, 26, 58);                          // cabin
    glColor3f(0.8f, 0.93f, 1);
    DrawRect(718, 142, 16, 20);                          // window
    for (int i = 0; i < 3; i++) {
        float x = i == 2 ? 722.0f : 555.0f + i * 55;
        glColor3f(0.08f, 0.08f, 0.08f); DrawCircle(x, 98, 18);
        glColor3f(0.7f, 0.7f, 0.7f);    DrawCircle(x, 98, 7);
    }
}

void DrawBoxes() {
    char t[8];
    for (int i = 0; i < boxCount; i++) {
        float x = boxX[i], y = boxY[i];
        if (boxState[i] == CARRIED) { x = HookX(); y = HookY() - BOX; }
        glColor3f(0.1f, 0.1f, 0.1f);      // outline
        DrawRect(x - 20, y, BOX, BOX);
        glColor3f(boxColor[i][0], boxColor[i][1], boxColor[i][2]);
        DrawRect(x - 18, y + 2, BOX - 4, BOX - 4);
        glColor3f(0, 0, 0);
        sprintf(t, "%dt", levelWeight[level][i]);       // weight
        DrawText(x - 9, y + 14, t);
    }
}

void DrawHUD() {
    char t[120];
    glColor3f(0.05f, 0.1f, 0.3f);
    sprintf(t, "LEVEL %d    DELIVERED %d/%d    TIME %02d:%02d    DROPS %d/%d    SCORE %d",
        level + 1, doneCount, boxCount, timeLeft / 60, timeLeft % 60, drops, MAX_DROPS, score);
    DrawText(20, 575, t);
    sprintf(t, "Swing %.1f deg    Load %d t    Wind %s    Best %d", angle * DEG,
        carried >= 0 ? levelWeight[level][carried] : 0,
        level == 0 ? "none" : (level == 1 ? "light" : "strong"), bestScore);
    DrawText(20, 550, t);
    glColor3f(1, 1, 1);
    DrawText(20, 12, "Arrows: move/cable   Space: grab/release   P: pause   R: restart   1-3: level   Esc: exit");

    if (!paused && gameState == PLAYING) return;
    glColor3f(0.08f, 0.12f, 0.25f);       // message panel
    DrawRect(200, 200, 400, 220);
    glColor3f(1, 1, 1);
    if (paused) { DrawText(365, 305, "PAUSED"); return; }
    DrawText(330, 385, gameState == WIN ? "YOU WIN!" :
        gameState == LEVEL_DONE ? "LEVEL COMPLETE" : "GAME OVER");
    sprintf(t, "Delivered: %d/%d", doneCount, boxCount); DrawText(240, 345, t);
    sprintf(t, "Gentle placements: %d", gentleCount);    DrawText(240, 320, t);
    sprintf(t, "Drops: %d    Time left: %d s", drops, timeLeft); DrawText(240, 295, t);
    sprintf(t, "Score: %d    Best: %d", score, bestScore); DrawText(240, 270, t);
    DrawText(240, 220, gameState == LEVEL_DONE ? "Press Enter for next level" : "Press R to play again");
}

void OnDisplay() {
    glClearColor(0.74f, 0.88f, 0.98f, 1); // light sky
    glClear(GL_COLOR_BUFFER_BIT);
    glLoadIdentity();
    DrawBackground();
    DrawCrane();
    DrawTruck();
    DrawCableAndHook();
    DrawBoxes();
    DrawHUD();
    glutSwapBuffers();
    UpdateGame();
    Sleep(20);
}

// ---------- keyboard ----------
void OnKeyPress(unsigned char key, int x, int y) {
    if (key == 27) exit(0);
    if (key == 'r' || key == 'R') NewGame(0);
    if (key >= '1' && key <= '3') NewGame(key - '1');
    if ((key == 'p' || key == 'P') && gameState == PLAYING) paused = !paused;
    if (key == 13 && gameState == LEVEL_DONE) LoadLevel(level + 1);
    if (key == ' ' && gameState == PLAYING && !paused) {
        if (carried >= 0) ReleaseBox();
        else if (falling < 0) GrabBox();
    }
}

void OnSpecialKeyPress(int key, int x, int y) {
    if (paused || gameState != PLAYING) return;
    switch (key) {
    case GLUT_KEY_LEFT:  targetX = trolleyX - 30; break;
    case GLUT_KEY_RIGHT: targetX = trolleyX + 30; break;
    case GLUT_KEY_DOWN:  cableLen += 6; break;
    case GLUT_KEY_UP:    cableLen -= 6; break;
    }
    if (targetX < 100) targetX = 100;
    if (targetX > 690) targetX = 690;
    if (cableLen < 40) cableLen = 40;
    if (cableLen > 420) cableLen = 420;
}

// ---------- initialisation ----------
void SetTransformations() {
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluOrtho2D(0, 800, 0, 600);
    glMatrixMode(GL_MODELVIEW);
}

void InitGraphics(int argc, char* argv[]) {
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGBA);
    glutInitWindowPosition(100, 100);
    glutInitWindowSize(800, 600);
    glutCreateWindow("Cargo Crane");
    glutDisplayFunc(OnDisplay);
    glutIdleFunc(OnDisplay);
    glutKeyboardFunc(OnKeyPress);
    glutSpecialFunc(OnSpecialKeyPress);
    SetTransformations();
    glutMainLoop();
}

int main(int argc, char* argv[]) {
    NewGame(0);
    InitGraphics(argc, argv);
    return 0;
}

