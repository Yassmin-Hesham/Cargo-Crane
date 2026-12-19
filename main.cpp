// Cargo Crane - 3D Computer Graphics project (C++20 / OpenGL / GLUT)
// Build as x86 (Win32) because glut32.lib is 32-bit.
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <math.h>
#include <gl/gl.h>
#include "glut.h"
#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "glu32.lib")
#pragma comment(lib, "glut32.lib")
#pragma comment(lib, "winmm.lib")

// ---------- constants (world playfield is 800 x 600 at z = 0) ----------
const float BOX = 40.0f, GROUND = 80.0f, BED_TOP = 130.0f, PIVOT_Y = 500.0f;
const float BARRIER_X = 455.0f, BARRIER_W = 24.0f;
const float DEG = 57.2958f;               // radians -> degrees
const int MAX_BOXES = 6, MAX_DROPS = 3, MAX_LEVELS = 5;
const int MAX_STARS = 70, MAX_STREAKS = 10, MAX_POPUPS = 8;
const int MAX_SHARDS = 36, MAX_RAIN = 55, MAX_SPARKLES = 80, MAX_EXHAUST = 18;
const int MAX_BRAKE_CHARGES = 3;

enum { RESTING, CARRIED, FALLING, SHATTERED }; // box states
enum { TITLE, PLAYING, LEVEL_DONE, GAME_OVER, WIN };
enum CamMode { CAM_FRONT = 0, CAM_SIDE3D = 1, CAM_TOP = 2, CAM_COUNT = 3 };
enum WeatherMode { WEATHER_DAY = 0, WEATHER_SUNSET = 1, WEATHER_NIGHT = 2, WEATHER_COUNT = 3 };
enum BoxMaterial { MAT_CARDBOARD = 0, MAT_WOOD = 1, MAT_GLASS = 2, MAT_STEEL = 3, MAT_COUNT = 4 };

struct CameraPreset {
    float x, y, z;
    float lookX, lookY, lookZ;
    const char* label;
};

const CameraPreset CAM_PRESETS[CAM_COUNT] = {
    { 400.0f, 295.0f, 790.0f, 400.0f, 290.0f, 0.0f, "Front" },
    { 170.0f, 405.0f, 760.0f, 410.0f, 255.0f, 0.0f, "3D Side" },
    { 400.0f, 880.0f, 340.0f, 400.0f, 180.0f, 0.0f, "Top" }
};

const char* const WEATHER_LABELS[WEATHER_COUNT] = { "Day", "Sunset", "Night" };
const char* const MATERIAL_LABELS[MAT_COUNT] = { "Cardboard", "Wood", "Glass!", "Steel" };

// ---------- level data (index 0 = level 1) ----------
const int levelBoxes[MAX_LEVELS] = { 4, 5, 6, 6, 6 };
const int levelTime[MAX_LEVELS] = { 90, 100, 110, 120, 130 };
const float levelWind[MAX_LEVELS] = { 0.0f, 0.03f, 0.06f, 0.045f, 0.075f };
const int levelWeight[MAX_LEVELS][MAX_BOXES] = {
    { 1,1,2,1 }, { 1,1,2,3,1 }, { 2,1,3,3,1,2 },
    { 1,2,3,2,3,2 }, { 2,3,1,3,2,3 }
};
const int levelMaterial[MAX_LEVELS][MAX_BOXES] = {
    { MAT_CARDBOARD, MAT_CARDBOARD, MAT_WOOD, MAT_GLASS },
    { MAT_CARDBOARD, MAT_GLASS, MAT_WOOD, MAT_STEEL, MAT_CARDBOARD },
    { MAT_WOOD, MAT_GLASS, MAT_STEEL, MAT_STEEL, MAT_CARDBOARD, MAT_GLASS },
    { MAT_CARDBOARD, MAT_GLASS, MAT_STEEL, MAT_WOOD, MAT_STEEL, MAT_GLASS },
    { MAT_WOOD, MAT_STEEL, MAT_GLASS, MAT_STEEL, MAT_GLASS, MAT_STEEL }
};
const int levelDefaultWeather[MAX_LEVELS] = {
    WEATHER_DAY, WEATHER_DAY, WEATHER_SUNSET, WEATHER_SUNSET, WEATHER_NIGHT
};
const float levelBarrierTop[MAX_LEVELS] = { 0.0f, 0.0f, 0.0f, 210.0f, 235.0f };
// Truck moves in levels 3, 4, and 5 with escalating speed
const float levelTruckSpeed[MAX_LEVELS] = { 0.0f, 0.0f, 0.25f, 0.38f, 0.55f };
const float levelTruckMinX[MAX_LEVELS] = { 520.0f, 520.0f, 494.0f, 484.0f, 478.0f };

// ---------- visual & audio structs ----------
struct Star { float x, y, z, phase; };
struct WindStreak { float x, y, z, len; };
struct RainDrop { float x, y, z; };
struct ExhaustPuff { float x, y, z, r; int life; };
struct FloatingPopup {
    float x, y, z;
    float r, g, b;
    int life;
    char text[48];
};
struct GlassShard {
    float x, y, z, vx, vy, vz, rx, ry, size;
    int life;
};
struct Sparkle {
    float x, y, z, vx, vy, vz, r, g, b, size;
    int life;
};

// ---------- in-memory WAV synthesizer (zero external files, non-blocking) ----------
const int SND_SR = 22050;
unsigned char wavGrab[44 + SND_SR / 10 * 2];
unsigned char wavDrop[44 + SND_SR / 9 * 2];
unsigned char wavDeliver[44 + SND_SR / 5 * 2];
unsigned char wavShatter[44 + SND_SR / 5 * 2];
unsigned char wavWarn[44 + SND_SR / 12 * 2];
unsigned char wavWin[44 + (int)(SND_SR * 0.35f) * 2];
bool soundMuted = false;

void BuildWavTone(unsigned char* buf, int sampleCount, float fStart, float fEnd, bool noise, bool arpeggio) {
    int dataBytes = sampleCount * 2;
    int fileSize = 36 + dataBytes;
    memcpy(buf, "RIFF", 4);
    memcpy(buf + 4, &fileSize, 4);
    memcpy(buf + 8, "WAVEfmt ", 8);
    uint32_t fmtLen = 16; uint16_t pcm = 1, ch = 1;
    uint32_t sr = SND_SR, byteRate = SND_SR * 2;
    uint16_t align = 2, bits = 16;
    memcpy(buf + 16, &fmtLen, 4);
    memcpy(buf + 20, &pcm, 2);
    memcpy(buf + 22, &ch, 2);
    memcpy(buf + 24, &sr, 4);
    memcpy(buf + 28, &byteRate, 4);
    memcpy(buf + 32, &align, 2);
    memcpy(buf + 34, &bits, 2);
    memcpy(buf + 36, "data", 4);
    memcpy(buf + 40, &dataBytes, 4);

    int16_t* out = (int16_t*)(buf + 44);
    float phase = 0.0f;
    uint32_t rng = 1337;
    for (int i = 0; i < sampleCount; i++) {
        float t = (float)i / (float)sampleCount;
        float env = (1.0f - t) * (t < 0.05f ? (t / 0.05f) : 1.0f);
        float s = 0.0f;
        if (noise) {
            rng = rng * 1664525u + 1013904223u;
            float n = ((float)((rng >> 16) & 0xFFFF) / 32768.0f) - 1.0f;
            float hi = sinf(2.0f * 3.14159f * (2200.0f - 1200.0f * t) * ((float)i / SND_SR));
            s = 0.65f * n + 0.35f * hi;
        } else {
            float freq = fStart + (fEnd - fStart) * t;
            if (arpeggio) {
                if (t < 0.33f) freq = 523.25f;
                else if (t < 0.66f) freq = 659.25f;
                else freq = 783.99f;
            }
            phase += 2.0f * 3.14159f * freq / (float)SND_SR;
            s = sinf(phase);
        }
        int val = (int)(s * env * 9500.0f);
        if (val > 32000) val = 32000;
        if (val < -32000) val = -32000;
        out[i] = (int16_t)val;
    }
}

void InitSounds() {
    BuildWavTone(wavGrab, SND_SR / 10, 420.0f, 680.0f, false, false);
    BuildWavTone(wavDrop, SND_SR / 9, 175.0f, 85.0f, false, false);
    BuildWavTone(wavDeliver, SND_SR / 5, 587.0f, 880.0f, false, false);
    BuildWavTone(wavShatter, SND_SR / 5, 0.0f, 0.0f, true, false);
    BuildWavTone(wavWarn, SND_SR / 12, 920.0f, 920.0f, false, false);
    BuildWavTone(wavWin, (int)(SND_SR * 0.35f), 523.0f, 784.0f, false, true);
}

void PlaySfx(const unsigned char* wav) {
    if (soundMuted) return;
    PlaySoundA((LPCSTR)wav, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

// ---------- game variables ----------
int winW = 800, winH = 600;
float boxX[MAX_BOXES], boxY[MAX_BOXES];   // boxX = centre, boxY = bottom
float boxSpawnX[MAX_BOXES];
int boxState[MAX_BOXES], shatterTimer[MAX_BOXES];
bool delivered[MAX_BOXES];
float trolleyX, targetX, trolleySpeed, cableLen;
float angle, angleSpeed;                  // cable swing (radians)
float landY, fallSpeed, lightAngle = 0.0f, cloudX = 0.0f;
float bedLeft = 520.0f, truckDir = -1.0f;
int carried, falling;                     // box index, or -1
bool fellOff, hardDrop, gentle, paused = false;
int level, boxCount, timeLeft, drops, doneCount, gentleCount, brakeCharges;
int score = 0, bestScore = 0, combo = 0, maxCombo = 0;
int gameState = TITLE, frameCount = 0;
time_t lastSecond;

// ---------- camera, weather & particles ----------
int camMode = CAM_FRONT;
int weatherMode = WEATHER_DAY;
bool manualWeather = false;
float camX = CAM_PRESETS[CAM_FRONT].x;
float camY = CAM_PRESETS[CAM_FRONT].y;
float camZ = CAM_PRESETS[CAM_FRONT].z;
float lookX = CAM_PRESETS[CAM_FRONT].lookX;
float lookY = CAM_PRESETS[CAM_FRONT].lookY;
float lookZ = CAM_PRESETS[CAM_FRONT].lookZ;

Star stars[MAX_STARS];
WindStreak windStreaks[MAX_STREAKS];
RainDrop rainDrops[MAX_RAIN];
ExhaustPuff exhaustPuffs[MAX_EXHAUST];
FloatingPopup popups[MAX_POPUPS];
GlassShard shards[MAX_SHARDS];
Sparkle sparkles[MAX_SPARKLES];

void InitEffects() {
    srand(42);
    for (int i = 0; i < MAX_STARS; i++) {
        stars[i].x = -250.0f + (float)(rand() % 1300);
        stars[i].y = 220.0f + (float)(rand() % 480);
        stars[i].z = -290.0f - (float)(rand() % 80);
        stars[i].phase = (float)(rand() % 628) / 100.0f;
    }
    for (int i = 0; i < MAX_STREAKS; i++) {
        windStreaks[i].x = (float)(rand() % 800);
        windStreaks[i].y = 140.0f + (float)(rand() % 330);
        windStreaks[i].z = -35.0f + (float)(rand() % 70);
        windStreaks[i].len = 28.0f + (float)(rand() % 34);
    }
    for (int i = 0; i < MAX_RAIN; i++) {
        rainDrops[i].x = -60.0f + (float)(rand() % 920);
        rainDrops[i].y = GROUND + (float)(rand() % 540);
        rainDrops[i].z = -120.0f + (float)(rand() % 240);
    }
    for (int i = 0; i < MAX_EXHAUST; i++) exhaustPuffs[i].life = 0;
    for (int i = 0; i < MAX_POPUPS; i++) popups[i].life = 0;
    for (int i = 0; i < MAX_SHARDS; i++) shards[i].life = 0;
    for (int i = 0; i < MAX_SPARKLES; i++) sparkles[i].life = 0;
}

void AddPopup(float x, float y, const char* text, float r, float g, float b) {
    int slot = 0;
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (popups[i].life <= 0) { slot = i; break; }
        if (popups[i].life < popups[slot].life) slot = i;
    }
    popups[slot].x = x;
    popups[slot].y = y;
    popups[slot].z = 28.0f;
    popups[slot].r = r;
    popups[slot].g = g;
    popups[slot].b = b;
    popups[slot].life = 70;
    snprintf(popups[slot].text, sizeof(popups[slot].text), "%s", text);
}

void SpawnGlassShatter(float cx, float cy) {
    int spawned = 0;
    for (int i = 0; i < MAX_SHARDS && spawned < 18; i++) {
        if (shards[i].life > 0) continue;
        shards[i].x = cx + ((rand() % 28) - 14);
        shards[i].y = cy + ((rand() % 24) - 6);
        shards[i].z = (float)((rand() % 28) - 14);
        shards[i].vx = ((rand() % 80) - 40) / 10.0f;
        shards[i].vy = 2.5f + (rand() % 45) / 10.0f;
        shards[i].vz = ((rand() % 80) - 40) / 10.0f;
        shards[i].rx = (float)(rand() % 360);
        shards[i].ry = (float)(rand() % 360);
        shards[i].size = 5.0f + (float)(rand() % 6);
        shards[i].life = 55 + (rand() % 20);
        spawned++;
    }
}

void SpawnSparkles(float cx, float cy, int count, bool confetti) {
    int spawned = 0;
    for (int i = 0; i < MAX_SPARKLES && spawned < count; i++) {
        if (sparkles[i].life > 0) continue;
        sparkles[i].x = cx + (confetti ? ((rand() % 600) - 300) : ((rand() % 30) - 15));
        sparkles[i].y = cy + (confetti ? (rand() % 80) : (rand() % 20));
        sparkles[i].z = (float)((rand() % 80) - 40);
        sparkles[i].vx = ((rand() % 60) - 30) / 12.0f;
        sparkles[i].vy = confetti ? (-1.0f - (rand() % 20) / 10.0f) : (2.0f + (rand() % 35) / 10.0f);
        sparkles[i].vz = ((rand() % 60) - 30) / 12.0f;
        if (confetti) {
            sparkles[i].r = 0.25f + (rand() % 75) / 100.0f;
            sparkles[i].g = 0.25f + (rand() % 75) / 100.0f;
            sparkles[i].b = 0.25f + (rand() % 75) / 100.0f;
            sparkles[i].size = 5.0f;
            sparkles[i].life = 90 + (rand() % 40);
        } else {
            sparkles[i].r = 1.0f;
            sparkles[i].g = 0.85f + (rand() % 15) / 100.0f;
            sparkles[i].b = 0.20f;
            sparkles[i].size = 3.5f;
            sparkles[i].life = 35 + (rand() % 18);
        }
        spawned++;
    }
}

// ---------- setup of a level ----------
void LoadLevel(int n) {
    level = n;
    boxCount = levelBoxes[n];
    timeLeft = levelTime[n];
    bedLeft = 520.0f;
    truckDir = -1.0f;
    brakeCharges = MAX_BRAKE_CHARGES;
    if (!manualWeather) weatherMode = levelDefaultWeather[n];

    float startX = levelBarrierTop[n] > 0 ? 105.0f : 110.0f;
    float stepX = levelBarrierTop[n] > 0 ? 58.0f : 60.0f;
    for (int i = 0; i < boxCount; i++) {
        boxSpawnX[i] = startX + i * stepX;
        boxX[i] = boxSpawnX[i];
        boxY[i] = GROUND;
        boxState[i] = RESTING;
        shatterTimer[i] = 0;
        delivered[i] = false;
    }
    trolleyX = targetX = 400.0f;
    trolleySpeed = angle = angleSpeed = 0.0f;
    cableLen = 150.0f;
    carried = falling = -1;
    drops = doneCount = gentleCount = 0;
    gameState = PLAYING;
    paused = false;
    lastSecond = time(0);
    for (int i = 0; i < MAX_POPUPS; i++) popups[i].life = 0;
    for (int i = 0; i < MAX_SHARDS; i++) shards[i].life = 0;
    for (int i = 0; i < MAX_EXHAUST; i++) exhaustPuffs[i].life = 0;
}

void NewGame(int n) {
    score = 0;
    combo = 0;
    maxCombo = 0;
    LoadLevel(n);
}

// ---------- helper functions ----------
float HookX() { return trolleyX + cableLen * sinf(angle); }
float HookY() { return PIVOT_Y - cableLen * cosf(angle); }
float BaseY(float x) { return x >= bedLeft ? BED_TOP : GROUND; }

void ActivateBrake() {
    if (gameState != PLAYING || paused || brakeCharges <= 0) return;
    brakeCharges--;
    angleSpeed *= 0.12f;
    angle *= 0.30f;
    AddPopup(HookX(), HookY() + 24.0f, "STABILIZED!", 0.45f, 0.90f, 1.0f);
    PlaySfx(wavGrab);
}

float SurfaceY(float x, float reach) {
    float top = BaseY(x + reach - 20.0f);
    if (x > bedLeft + 172.0f) top = 170.0f;     // truck cabin
    if (levelBarrierTop[level] > 0 &&
        fabsf(x - BARRIER_X) < BARRIER_W / 2.0f + (reach == BOX ? 20.0f : 8.0f) &&
        levelBarrierTop[level] > top)
        top = levelBarrierTop[level];
    for (int i = 0; i < boxCount; i++)
        if (boxState[i] == RESTING && fabsf(x - boxX[i]) < reach && boxY[i] + BOX > top)
            top = boxY[i] + BOX;
    return top;
}

bool HasBoxOnTop(int b) {
    for (int i = 0; i < boxCount; i++)
        if (boxState[i] == RESTING && boxY[i] > boxY[b] && fabsf(boxX[i] - boxX[b]) < BOX)
            return true;
    return false;
}

float FreeSpot(float x) {
    float groundMax = levelBarrierTop[level] > 0 ? (BARRIER_X - BARRIER_W / 2.0f - 20.0f) : (bedLeft - 20.0f);
    for (int d = 0; d < 700; d += 2)
        for (int side = -1; side <= 1; side += 2) {
            float c = x + side * d;
            bool ok = (c >= 100.0f && c <= groundMax) || (c >= bedLeft + 20.0f && c <= bedLeft + 170.0f);
            for (int i = 0; i < boxCount && ok; i++)
                if (boxState[i] == RESTING && fabsf(c - boxX[i]) < BOX) ok = false;
            if (ok) return c;
        }
    return x;
}

void EvaluateDropTarget(bool relocateOnHazard, float* outX, float* outY, bool* outHazard) {
    float x = HookX();
    if (x >= bedLeft) {
        if (x < bedLeft + 20.0f) x = bedLeft + 20.0f;
        if (x > bedLeft + 170.0f) x = bedLeft + 170.0f;
    } else {
        if (x < 100.0f) x = 100.0f;
        if (levelBarrierTop[level] == 0 && x > bedLeft - 20.0f) x = bedLeft - 20.0f;
    }

    int under = -1;
    for (int i = 0; i < boxCount; i++) {
        if (boxState[i] != RESTING || fabsf(x - boxX[i]) >= BOX) continue;
        if (under < 0 || boxY[i] > boxY[under] ||
            (boxY[i] == boxY[under] && fabsf(x - boxX[i]) < fabsf(x - boxX[under])))
            under = i;
    }

    bool hazard = false;
    float y = BaseY(x);
    if (under >= 0) {
        if (fabsf(x - boxX[under]) > BOX / 2.0f || boxY[under] > BaseY(boxX[under])) {
            hazard = true;
            if (relocateOnHazard) { x = FreeSpot(x); y = BaseY(x); }
        } else {
            y = boxY[under] + BOX;
        }
    }
    if (levelBarrierTop[level] > 0 && x > BARRIER_X - BARRIER_W / 2.0f - 20.0f && x < bedLeft) {
        hazard = true;
        if (relocateOnHazard) {
            x = FreeSpot(x);
            y = BaseY(x);
        } else if (fabsf(x - BARRIER_X) < BARRIER_W / 2.0f + 20.0f && levelBarrierTop[level] > y) {
            y = levelBarrierTop[level];
        }
    }

    *outX = x;
    *outY = y;
    *outHazard = hazard;
}

void ComputeDropPreview(float* outX, float* outY, int* outStatus) {
    bool hazard = false;
    EvaluateDropTarget(false, outX, outY, &hazard);
    if (carried >= 0 && levelMaterial[level][carried] == MAT_GLASS && (HookY() - BOX) - *outY > 50.0f)
        hazard = true;
    *outStatus = hazard ? 2 : (*outX >= bedLeft ? 0 : 1);
}

void EndGame(int result) {
    gameState = result;
    if (score > bestScore) bestScore = score;
    if (result == WIN) {
        PlaySfx(wavWin);
        SpawnSparkles(400.0f, 520.0f, 50, true);
    } else if (result == LEVEL_DONE) {
        PlaySfx(wavWin);
    }
}

// ---------- grab and release ----------
void GrabBox() {
    for (int i = 0; i < boxCount; i++)
        if (boxState[i] == RESTING && !delivered[i] && !HasBoxOnTop(i) &&
            fabsf(HookX() - boxX[i]) < 22.0f && fabsf(HookY() - (boxY[i] + BOX)) < 12.0f) {
            carried = i;
            boxState[i] = CARRIED;
            PlaySfx(wavGrab);
            return;
        }
}

void ReleaseBox() {
    int b = carried;
    float x = 0.0f;
    float startY = HookY() - BOX;
    EvaluateDropTarget(true, &x, &landY, &fellOff);

    float maxSafeDrop = (levelMaterial[level][b] == MAT_GLASS) ? 50.0f : 80.0f;
    hardDrop = (startY - landY > maxSafeDrop);
    gentle = !fellOff && (startY - landY < 15.0f) && (fabsf(angle) < 0.1f);
    boxX[b] = x;
    boxY[b] = startY;
    boxState[b] = FALLING;
    falling = b;
    carried = -1;
    fallSpeed = 0.0f;
}

void LandBox() {
    int b = falling;
    int mat = levelMaterial[level][b];
    boxY[b] = landY;
    falling = -1;

    if (mat == MAT_GLASS && (fellOff || hardDrop)) {
        drops++;
        combo = 0;
        score -= 50;
        if (score < 0) score = 0;
        boxState[b] = SHATTERED;
        shatterTimer[b] = 45;
        SpawnGlassShatter(boxX[b], landY + BOX * 0.5f);
        AddPopup(boxX[b], landY + 50.0f, "GLASS SHATTERED! -50", 0.55f, 0.90f, 1.0f);
        PlaySfx(wavShatter);
        if (drops >= MAX_DROPS) EndGame(GAME_OVER);
        return;
    }

    boxState[b] = RESTING;

    if (fellOff || hardDrop) {
        drops++;
        combo = 0;
        score -= 50;
        if (score < 0) score = 0;
        AddPopup(boxX[b], boxY[b] + 48.0f, fellOff ? "FELL OFF -50" : "HARD DROP -50", 1.0f, 0.28f, 0.25f);
        PlaySfx(wavDrop);
    }

    if (boxX[b] >= bedLeft) {
        delivered[b] = true;
        doneCount++;
        int gained = 100;
        if (gentle) { gained += 50; gentleCount++; }
        if (!fellOff && !hardDrop) {
            combo++;
            if (combo > maxCombo) maxCombo = combo;
            gained += combo * 25;
            SpawnSparkles(boxX[b], boxY[b] + 25.0f, 18, false);
            PlaySfx(wavDeliver);
        } else {
            PlaySfx(wavDrop);
        }
        score += gained;
        if (score > bestScore) bestScore = score;

        char msg[48];
        if (!fellOff && !hardDrop && combo > 1 && gentle)
            snprintf(msg, sizeof(msg), "+%d GENTLE x%d!", gained, combo);
        else if (!fellOff && !hardDrop && combo > 1)
            snprintf(msg, sizeof(msg), "+%d COMBO x%d!", gained, combo);
        else if (gentle)
            snprintf(msg, sizeof(msg), "+%d GENTLE!", gained);
        else
            snprintf(msg, sizeof(msg), "+%d", gained);
        AddPopup(boxX[b], boxY[b] + 50.0f, msg, 0.25f, 1.0f, 0.45f);
    } else if (!fellOff && !hardDrop) {
        PlaySfx(wavDrop);
    }

    if (drops >= MAX_DROPS) EndGame(GAME_OVER);
    else if (doneCount == boxCount) {
        score += timeLeft * 2;
        EndGame(level == MAX_LEVELS - 1 ? WIN : LEVEL_DONE);
    }
}

void UpdateCamera() {
    if (gameState == TITLE) {
        float orbit = frameCount * 0.012f;
        camX = 400.0f + 260.0f * sinf(orbit);
        camY = 365.0f + 35.0f * cosf(orbit * 0.7f);
        camZ = 730.0f + 60.0f * cosf(orbit);
        lookX = 400.0f;
        lookY = 260.0f;
        lookZ = 0.0f;
        return;
    }
    const CameraPreset& tgt = CAM_PRESETS[camMode];
    const float ease = 0.14f;
    camX += (tgt.x - camX) * ease;
    camY += (tgt.y - camY) * ease;
    camZ += (tgt.z - camZ) * ease;
    lookX += (tgt.lookX - lookX) * ease;
    lookY += (tgt.lookY - lookY) * ease;
    lookZ += (tgt.lookZ - lookZ) * ease;
}

void UpdateParticles() {
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (popups[i].life > 0) { popups[i].y += 0.7f; popups[i].life--; }
    }
    for (int i = 0; i < MAX_SHARDS; i++) {
        if (shards[i].life <= 0) continue;
        shards[i].vy -= 0.35f;
        shards[i].x += shards[i].vx;
        shards[i].y += shards[i].vy;
        shards[i].z += shards[i].vz;
        if (shards[i].y < GROUND + 2.0f) {
            shards[i].y = GROUND + 2.0f;
            shards[i].vy = -shards[i].vy * 0.25f;
            shards[i].vx *= 0.7f;
            shards[i].vz *= 0.7f;
        }
        shards[i].rx += 9.0f;
        shards[i].ry += 11.0f;
        shards[i].life--;
    }
    for (int i = 0; i < MAX_SPARKLES; i++) {
        if (sparkles[i].life <= 0) continue;
        sparkles[i].x += sparkles[i].vx;
        sparkles[i].y += sparkles[i].vy;
        sparkles[i].z += sparkles[i].vz;
        if (gameState != WIN) sparkles[i].vy -= 0.14f;
        sparkles[i].life--;
    }
    if (gameState == WIN && frameCount % 8 == 0) SpawnSparkles(400.0f, 540.0f, 6, true);

    for (int i = 0; i < MAX_EXHAUST; i++) {
        if (exhaustPuffs[i].life <= 0) continue;
        exhaustPuffs[i].y += 0.85f;
        exhaustPuffs[i].x -= 0.25f;
        exhaustPuffs[i].r += 0.12f;
        exhaustPuffs[i].life--;
    }
    if (weatherMode == WEATHER_NIGHT) {
        float windPush = 1.2f + levelWind[level] * 35.0f;
        for (int i = 0; i < MAX_RAIN; i++) {
            rainDrops[i].y -= 11.5f;
            rainDrops[i].x += windPush;
            if (rainDrops[i].y < GROUND) {
                rainDrops[i].y = 600.0f + (float)(rand() % 40);
                rainDrops[i].x = -60.0f + (float)(rand() % 920);
            }
        }
    }
}

// ---------- game logic, once per frame ----------
void UpdateGame() {
    UpdateCamera();
    UpdateParticles();

    if (paused) { lastSecond = time(0); return; }
    frameCount++;
    bool urgentTime = (gameState == PLAYING && timeLeft <= 10);
    lightAngle += urgentTime ? 22.0f : 8.0f;
    cloudX += 0.4f;
    if (cloudX > 900.0f) cloudX = 0.0f;

    if (gameState != PLAYING) return;

    for (int i = 0; i < boxCount; i++) {
        if (boxState[i] == SHATTERED && --shatterTimer[i] <= 0) {
            boxX[i] = FreeSpot(boxSpawnX[i]);
            boxY[i] = GROUND;
            boxState[i] = RESTING;
            delivered[i] = false;
            AddPopup(boxX[i], GROUND + 48.0f, "NEW GLASS CRATE", 0.7f, 0.92f, 1.0f);
        }
    }

    if (levelWind[level] > 0.0f) {
        float wSpeed = 4.0f + levelWind[level] * 95.0f;
        for (int i = 0; i < MAX_STREAKS; i++) {
            windStreaks[i].x += wSpeed;
            if (windStreaks[i].x > 840.0f) windStreaks[i].x = -60.0f;
        }
    }

    if (time(0) != lastSecond) {
        lastSecond = time(0);
        if (--timeLeft <= 0) { timeLeft = 0; EndGame(GAME_OVER); return; }
        if (timeLeft <= 10) PlaySfx(wavWarn);
    }

    // Moving truck in levels 3, 4, and 5
    float tSpeed = levelTruckSpeed[level];
    if (tSpeed > 0.0f) {
        float oldBed = bedLeft;
        float minBed = levelTruckMinX[level];
        bedLeft += truckDir * tSpeed;
        if (bedLeft <= minBed) { bedLeft = minBed; truckDir = 1.0f; }
        else if (bedLeft >= 520.0f) { bedLeft = 520.0f; truckDir = -1.0f; }
        float dx = bedLeft - oldBed;
        for (int i = 0; i < boxCount; i++)
            if (boxState[i] == RESTING && delivered[i]) boxX[i] += dx;
        if (falling >= 0 && boxX[falling] >= bedLeft) boxX[falling] += dx;

        if (frameCount % 9 == 0) {
            for (int i = 0; i < MAX_EXHAUST; i++) {
                if (exhaustPuffs[i].life <= 0) {
                    exhaustPuffs[i].x = bedLeft + 190.0f;
                    exhaustPuffs[i].y = 178.0f;
                    exhaustPuffs[i].z = -18.0f;
                    exhaustPuffs[i].r = 3.2f;
                    exhaustPuffs[i].life = 32;
                    break;
                }
            }
        }
    }

    float prevHookX = HookX();

    int weight = carried >= 0 ? levelWeight[level][carried] : 1;
    float maxSpeed = 6.0f / (1.0f + 0.4f * (weight - 1));
    float wanted = (targetX - trolleyX) * 0.15f;
    if (wanted > maxSpeed) wanted = maxSpeed;
    if (wanted < -maxSpeed) wanted = -maxSpeed;
    float oldSpeed = trolleySpeed;
    trolleySpeed += (wanted - trolleySpeed) * 0.2f;
    trolleyX += trolleySpeed;

    float wind = 0.0f;
    if (carried >= 0) {
        float matWindScale = (levelMaterial[level][carried] == MAT_CARDBOARD) ? 1.25f :
                             (levelMaterial[level][carried] == MAT_STEEL ? 0.70f : 1.0f);
        wind = levelWind[level] * matWindScale * (0.6f + 0.4f * sinf(frameCount * 0.02f)) / weight;
    }
    float accel = trolleySpeed - oldSpeed;
    angleSpeed += (-0.5f * sinf(angle) + (wind - accel) * cosf(angle)) / cableLen;
    angleSpeed *= 0.98f;
    angle += angleSpeed;

    if (levelBarrierTop[level] > 0) {
        float halfObj = (carried >= 0 ? BOX / 2.0f : 8.0f);
        float objBottom = HookY() - (carried >= 0 ? BOX : 0.0f);
        if (objBottom < levelBarrierTop[level] - 2.0f) {
            float leftBound = BARRIER_X - BARRIER_W / 2.0f - halfObj;
            float rightBound = BARRIER_X + BARRIER_W / 2.0f + halfObj;
            if (prevHookX <= BARRIER_X && HookX() > leftBound) {
                trolleyX -= (HookX() - leftBound + 0.01f);
                if (targetX > trolleyX) targetX = trolleyX;
                trolleySpeed = 0.0f;
                angleSpeed = -fabsf(angleSpeed) * 0.4f;
            } else if (prevHookX >= BARRIER_X && HookX() < rightBound) {
                trolleyX += (rightBound - HookX() + 0.01f);
                if (targetX < trolleyX) targetX = trolleyX;
                trolleySpeed = 0.0f;
                angleSpeed = fabsf(angleSpeed) * 0.4f;
            }
        }
    }

    float minY = carried >= 0 ? SurfaceY(HookX(), BOX) + BOX : SurfaceY(HookX(), 22.0f);
    if (HookY() < minY) cableLen = (PIVOT_Y - minY) / cosf(angle);

    if (falling >= 0) {
        fallSpeed += 0.6f;
        boxY[falling] -= fallSpeed;
        if (boxY[falling] <= landY) LandBox();
    }
}

// ---------- 3D drawing primitives ----------
void DrawBox3D(float cx, float cy, float cz, float w, float h, float d) {
    glPushMatrix();
    glTranslatef(cx, cy, cz);
    glScalef(w, h, d);
    glutSolidCube(1.0);
    glPopMatrix();
}

void DrawBox3DBounds(float x, float y, float cz, float w, float h, float d) {
    DrawBox3D(x + w * 0.5f, y + h * 0.5f, cz, w, h, d);
}

void DrawTextAt(float x, float y, float z, const char* text) {
    glRasterPos3f(x, y, z);
    for (int i = 0; text[i] != '\0'; i++)
        glutBitmapCharacter(GLUT_BITMAP_HELVETICA_18, text[i]);
}

void SetSurfaceFinish(float specLevel, float shininess) {
    GLfloat spec[] = { specLevel, specLevel, specLevel, 1.0f };
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, spec);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, shininess);
}

struct AtmospherePreset {
    GLfloat sky[4];
    GLfloat fog[4];
    GLfloat amb[4];
    GLfloat dif[4];
    GLfloat spc[4];
    GLfloat pos[4];
};

const AtmospherePreset ATMOS_PRESETS[WEATHER_COUNT] = {
    { {0.56f,0.80f,0.96f,1.0f}, {0.56f,0.80f,0.96f,1.0f}, {0.40f,0.42f,0.46f,1.0f}, {0.95f,0.94f,0.88f,1.0f}, {0.90f,0.90f,0.88f,1.0f}, {620.0f,700.0f,480.0f,1.0f} },
    { {0.86f,0.44f,0.27f,1.0f}, {0.86f,0.46f,0.28f,1.0f}, {0.36f,0.22f,0.20f,1.0f}, {1.00f,0.62f,0.32f,1.0f}, {0.95f,0.68f,0.40f,1.0f}, {640.0f,340.0f,320.0f,1.0f} },
    { {0.04f,0.06f,0.16f,1.0f}, {0.04f,0.06f,0.16f,1.0f}, {0.16f,0.19f,0.30f,1.0f}, {0.36f,0.42f,0.62f,1.0f}, {0.45f,0.52f,0.72f,1.0f}, {180.0f,650.0f,380.0f,1.0f} }
};

void SetupAtmosphereAndLights() {
    const AtmospherePreset& at = ATMOS_PRESETS[weatherMode];
    glClearColor(at.sky[0], at.sky[1], at.sky[2], at.sky[3]);
    glLightfv(GL_LIGHT0, GL_AMBIENT, at.amb);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, at.dif);
    glLightfv(GL_LIGHT0, GL_SPECULAR, at.spc);
    glLightfv(GL_LIGHT0, GL_POSITION, at.pos);

    if (weatherMode == WEATHER_NIGHT) {
        GLfloat l1Amb[] = { 0.0f, 0.0f, 0.0f, 1.0f };
        GLfloat l1Dif[] = { 1.0f, 0.92f, 0.60f, 1.0f };
        GLfloat l1Pos[] = { bedLeft + 219.0f, 128.0f, 0.0f, 1.0f };
        GLfloat l1Dir[] = { 1.0f, -0.15f, 0.0f };
        glEnable(GL_LIGHT1);
        glLightfv(GL_LIGHT1, GL_AMBIENT, l1Amb);
        glLightfv(GL_LIGHT1, GL_DIFFUSE, l1Dif);
        glLightfv(GL_LIGHT1, GL_POSITION, l1Pos);
        glLightfv(GL_LIGHT1, GL_SPOT_DIRECTION, l1Dir);
        glLightf(GL_LIGHT1, GL_SPOT_CUTOFF, 36.0f);
        glLightf(GL_LIGHT1, GL_SPOT_EXPONENT, 6.0f);
    } else {
        glDisable(GL_LIGHT1);
    }

    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogfv(GL_FOG_COLOR, at.fog);
    glFogf(GL_FOG_START, 920.0f);
    glFogf(GL_FOG_END, 2300.0f);
    SetSurfaceFinish(0.15f, 16.0f);
}

void DrawSkyBackdropAndCelestials() {
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);

    if (weatherMode == WEATHER_SUNSET) {
        glDepthMask(GL_FALSE);
        glBegin(GL_QUADS);
        glColor3f(0.95f, 0.56f, 0.25f);
        glVertex3f(-700.0f, 0.0f, -420.0f);
        glVertex3f(1500.0f, 0.0f, -420.0f);
        glColor3f(0.28f, 0.14f, 0.36f);
        glVertex3f(1500.0f, 900.0f, -420.0f);
        glVertex3f(-700.0f, 900.0f, -420.0f);
        glEnd();
        glDepthMask(GL_TRUE);
    }

    if (weatherMode == WEATHER_NIGHT) {
        glPointSize(2.2f);
        glBegin(GL_POINTS);
        for (int i = 0; i < MAX_STARS; i++) {
            float twinkle = 0.55f + 0.45f * sinf(frameCount * 0.06f + stars[i].phase);
            glColor3f(twinkle, twinkle, 0.95f * twinkle + 0.05f);
            glVertex3f(stars[i].x, stars[i].y, stars[i].z);
        }
        glEnd();

        glPushMatrix();
        glTranslatef(145.0f, 485.0f, -240.0f);
        glColor3f(0.93f, 0.95f, 1.0f);
        glutSolidSphere(26.0, 20, 20);
        glPopMatrix();
    } else {
        float sunY = (weatherMode == WEATHER_DAY) ? 495.0f : 275.0f;
        float sunX = (weatherMode == WEATHER_DAY) ? 670.0f : 630.0f;
        glPushMatrix();
        glTranslatef(sunX, sunY, -240.0f);
        if (weatherMode == WEATHER_DAY) glColor3f(1.0f, 0.93f, 0.40f);
        else glColor3f(1.0f, 0.48f, 0.12f);
        glutSolidSphere(30.0, 20, 20);

        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        if (weatherMode == WEATHER_DAY) glColor4f(1.0f, 0.95f, 0.55f, 0.25f);
        else glColor4f(1.0f, 0.50f, 0.15f, 0.30f);
        glutSolidSphere(46.0, 20, 20);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glPopMatrix();
    }

    glEnable(GL_FOG);
    glEnable(GL_LIGHTING);
}

void DrawTree3D(float x, float z, float scale) {
    glColor3f(0.42f, 0.26f, 0.14f);
    DrawBox3DBounds(x - 4.0f * scale, GROUND, z, 8.0f * scale, 28.0f * scale, 8.0f * scale);

    glColor3f(0.16f, 0.46f, 0.20f);
    for (int layer = 0; layer < 2; layer++) {
        glPushMatrix();
        glTranslatef(x, GROUND + (22.0f + layer * 18.0f) * scale, z);
        glRotatef(-90.0f, 1.0f, 0.0f, 0.0f);
        glutSolidCone((24.0f - layer * 5.0f) * scale, 34.0f * scale, 10, 2);
        glPopMatrix();
    }
}

void DrawWarehouse3D() {
    // Loading-yard warehouse in background left (z = -165, clear of playfield)
    glColor3f(0.55f, 0.58f, 0.64f);
    DrawBox3DBounds(70.0f, GROUND, -170.0f, 180.0f, 115.0f, 80.0f);

    // Roof overhang & trim
    glColor3f(0.75f, 0.26f, 0.22f);
    DrawBox3DBounds(62.0f, GROUND + 115.0f, -170.0f, 196.0f, 14.0f, 88.0f);

    // Roll-up bay door facing crane
    glColor3f(0.24f, 0.28f, 0.34f);
    DrawBox3DBounds(115.0f, GROUND, -128.0f, 90.0f, 75.0f, 4.0f);

    // Warm loading dock sign light
    if (weatherMode == WEATHER_NIGHT) glDisable(GL_LIGHTING);
    glColor3f(0.98f, 0.78f, 0.20f);
    DrawBox3DBounds(125.0f, GROUND + 82.0f, -127.0f, 70.0f, 14.0f, 4.0f);
    if (weatherMode == WEATHER_NIGHT) glEnable(GL_LIGHTING);
}

void DrawBackground3D() {
    DrawSkyBackdropAndCelestials();

    // 3D drifting clouds
    if (weatherMode == WEATHER_DAY) glColor3f(0.97f, 0.98f, 1.0f);
    else if (weatherMode == WEATHER_SUNSET) glColor3f(0.98f, 0.72f, 0.60f);
    else glColor3f(0.18f, 0.22f, 0.35f);

    for (int i = 0; i < 3; i++) {
        float x = fmodf(cloudX + i * 320.0f, 960.0f) - 80.0f;
        float y = 435.0f - (i % 2) * 70.0f;
        float z = -150.0f - i * 22.0f;
        glPushMatrix();
        glTranslatef(x, y, z);
        glutSolidSphere(20.0, 14, 14);
        glTranslatef(22.0f, 9.0f, 6.0f);
        glutSolidSphere(26.0, 14, 14);
        glTranslatef(24.0f, -8.0f, -4.0f);
        glutSolidSphere(19.0, 14, 14);
        glPopMatrix();
    }

    // Grass yard floor
    glColor3f(0.24f, 0.42f, 0.24f);
    DrawBox3D(400.0f, GROUND - 22.0f, -210.0f, 1800.0f, 40.0f, 240.0f);
    DrawBox3D(400.0f, GROUND - 22.0f, 165.0f, 1800.0f, 40.0f, 150.0f);

    // Asphalt road slab
    glColor3f(0.34f, 0.35f, 0.39f);
    DrawBox3D(400.0f, GROUND * 0.5f, 0.0f, 1800.0f, GROUND, 180.0f);

    // Curbs & road marks
    glColor3f(0.58f, 0.59f, 0.62f);
    DrawBox3D(400.0f, GROUND + 1.5f, -92.0f, 1800.0f, 5.0f, 8.0f);
    DrawBox3D(400.0f, GROUND + 1.5f, 92.0f, 1800.0f, 5.0f, 8.0f);
    glColor3f(0.95f, 0.95f, 0.95f);
    for (int x = -120; x < 920; x += 90)
        DrawBox3D((float)x + 20.0f, GROUND + 0.6f, 0.0f, 40.0f, 1.2f, 6.0f);

    DrawWarehouse3D();
    DrawTree3D(310.0f, -155.0f, 1.1f);
    DrawTree3D(490.0f, -175.0f, 0.95f);
    DrawTree3D(690.0f, -155.0f, 1.2f);
    DrawTree3D(-15.0f, -135.0f, 1.0f);

    // Roadside streetlamps
    const float lampX[3] = { 165.0f, 400.0f, 635.0f };
    for (int i = 0; i < 3; i++) {
        glColor3f(0.24f, 0.26f, 0.30f);
        DrawBox3DBounds(lampX[i] - 3.0f, GROUND, -82.0f, 6.0f, 130.0f, 6.0f);
        DrawBox3DBounds(lampX[i] - 3.0f, GROUND + 126.0f, -72.0f, 6.0f, 5.0f, 24.0f);

        if (weatherMode == WEATHER_NIGHT) glDisable(GL_LIGHTING);
        glColor3f(weatherMode == WEATHER_NIGHT ? 1.0f : 0.72f,
                  weatherMode == WEATHER_NIGHT ? 0.92f : 0.74f,
                  weatherMode == WEATHER_NIGHT ? 0.50f : 0.78f);
        glPushMatrix();
        glTranslatef(lampX[i], GROUND + 123.0f, -62.0f);
        glutSolidSphere(6.5, 10, 10);
        glPopMatrix();
        if (weatherMode == WEATHER_NIGHT) glEnable(GL_LIGHTING);
    }
}

void DrawCrane3D() {
    const float zRail = 46.0f;

    glColor3f(0.92f, 0.68f, 0.05f);
    for (int s = -1; s <= 1; s += 2) {
        float z = s * zRail;
        DrawBox3DBounds(41.0f, GROUND, z, 18.0f, 440.0f, 14.0f);
        DrawBox3DBounds(741.0f, GROUND, z, 18.0f, 440.0f, 14.0f);
        DrawBox3DBounds(25.0f, 520.0f, z, 750.0f, 20.0f, 14.0f);
    }

    glColor3f(0.76f, 0.54f, 0.04f);
    DrawBox3D(50.0f, 530.0f, 0.0f, 18.0f, 20.0f, zRail * 2.0f + 14.0f);
    DrawBox3D(750.0f, 530.0f, 0.0f, 18.0f, 20.0f, zRail * 2.0f + 14.0f);
    DrawBox3D(50.0f, 290.0f, 0.0f, 12.0f, 12.0f, zRail * 2.0f);
    DrawBox3D(750.0f, 290.0f, 0.0f, 12.0f, 12.0f, zRail * 2.0f);
    DrawBox3D(50.0f, GROUND + 5.0f, 0.0f, 28.0f, 10.0f, zRail * 2.0f + 22.0f);
    DrawBox3D(750.0f, GROUND + 5.0f, 0.0f, 28.0f, 10.0f, zRail * 2.0f + 22.0f);

    glColor3f(0.25f, 0.27f, 0.32f);
    DrawBox3D(trolleyX, 514.0f, 0.0f, 56.0f, 16.0f, zRail * 2.0f + 8.0f);
    DrawBox3D(trolleyX, 504.0f, 0.0f, 44.0f, 12.0f, 36.0f);

    glColor3f(0.12f, 0.12f, 0.14f);
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            glPushMatrix();
            glTranslatef(trolleyX + sx * 18.0f, 522.0f, sz * zRail);
            glutSolidTorus(2.2, 5.0, 10, 16);
            glPopMatrix();
        }
    }

    bool urgent = (gameState == PLAYING && timeLeft <= 10);
    float pulse = 0.65f + 0.35f * sinf(frameCount * 0.35f);

    glColor3f(0.20f, 0.20f, 0.22f);
    DrawBox3D(758.0f, 543.0f, zRail, 16.0f, 6.0f, 16.0f);

    glPushMatrix();
    glTranslatef(758.0f, 558.0f, zRail);
    glDisable(GL_LIGHTING);

    glPushMatrix();
    glRotatef(lightAngle, 0.0f, 1.0f, 0.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    if (urgent) glColor4f(1.0f, 0.12f * pulse, 0.10f * pulse, 0.58f);
    else glColor4f(1.0f, 0.85f, 0.28f, 0.45f);
    for (int s = -1; s <= 1; s += 2) {
        glPushMatrix();
        glRotatef(s * 90.0f, 0.0f, 1.0f, 0.0f);
        glTranslatef(0.0f, 0.0f, -38.0f);
        glutSolidCone(12.0, 38.0, 12, 2);
        glPopMatrix();
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glPopMatrix();

    if (urgent) glColor3f(1.0f, 0.08f, 0.08f);
    else glColor3f(1.0f, 0.50f, 0.0f);
    glutSolidSphere(12.0, 16, 16);

    glEnable(GL_LIGHTING);
    glPopMatrix();
}

void DrawCableAndHook3D() {
    glPushMatrix();
    glTranslatef(trolleyX, PIVOT_Y, 0.0f);
    glRotatef(angle * DEG, 0.0f, 0.0f, 1.0f);

    glColor3f(0.18f, 0.18f, 0.20f);
    DrawBox3D(0.0f, -cableLen * 0.5f, 0.0f, 3.2f, cableLen, 3.2f);

    glColor3f(0.32f, 0.34f, 0.38f);
    glPushMatrix();
    glTranslatef(0.0f, -cableLen + 6.0f, 0.0f);
    glutSolidSphere(5.5, 12, 12);
    glPopMatrix();

    glColor3f(0.12f, 0.12f, 0.14f);
    DrawBox3D(0.0f, -cableLen + 3.0f, 0.0f, 20.0f, 6.0f, 18.0f);
    glPopMatrix();
}

void DrawBarrier3D() {
    if (levelBarrierTop[level] <= 0.0f) return;
    float h = levelBarrierTop[level] - GROUND;
    float d = 66.0f;

    glColor3f(0.14f, 0.14f, 0.16f);
    DrawBox3DBounds(BARRIER_X - BARRIER_W * 0.5f - 2.0f, GROUND, 0.0f, BARRIER_W + 4.0f, 10.0f, d + 6.0f);

    glColor3f(0.95f, 0.78f, 0.08f);
    DrawBox3DBounds(BARRIER_X - BARRIER_W * 0.5f, GROUND + 2.0f, 0.0f, BARRIER_W, h - 12.0f, d);

    glColor3f(0.12f, 0.12f, 0.14f);
    for (float y = GROUND + 10.0f; y < levelBarrierTop[level] - 20.0f; y += 24.0f)
        DrawBox3DBounds(BARRIER_X - BARRIER_W * 0.5f - 0.8f, y, 0.0f, BARRIER_W + 1.6f, 10.0f, d + 1.6f);

    glColor3f(0.88f, 0.18f, 0.15f);
    DrawBox3DBounds(BARRIER_X - BARRIER_W * 0.5f - 1.0f, levelBarrierTop[level] - 10.0f, 0.0f, BARRIER_W + 2.0f, 10.0f, d + 2.0f);
}

void DrawTruck3D() {
    const float truckD = 56.0f;

    glColor3f(0.12f, 0.12f, 0.15f);
    DrawBox3DBounds(bedLeft + 10.0f, 102.0f, 0.0f, 195.0f, 14.0f, 38.0f);

    glColor3f(0.18f, 0.19f, 0.23f);
    DrawBox3DBounds(bedLeft, BED_TOP - 14.0f, 0.0f, 190.0f, 14.0f, truckD);
    glColor3f(0.32f, 0.34f, 0.38f);
    DrawBox3DBounds(bedLeft, BED_TOP - 2.0f, -truckD * 0.5f + 2.0f, 190.0f, 5.0f, 4.0f);
    DrawBox3DBounds(bedLeft, BED_TOP - 2.0f, truckD * 0.5f - 2.0f, 190.0f, 5.0f, 4.0f);

    // Exhaust stack behind cab
    glColor3f(0.45f, 0.47f, 0.52f);
    DrawBox3DBounds(bedLeft + 188.0f, 128.0f, -18.0f, 4.0f, 48.0f, 4.0f);

    glColor3f(0.85f, 0.30f, 0.20f);
    DrawBox3DBounds(bedLeft + 192.0f, 112.0f, 0.0f, 28.0f, 58.0f, truckD - 4.0f);

    glColor3f(0.74f, 0.90f, 0.98f);
    DrawBox3DBounds(bedLeft + 218.5f, 140.0f, 0.0f, 3.0f, 22.0f, truckD - 12.0f);
    DrawBox3DBounds(bedLeft + 198.0f, 142.0f, 0.0f, 16.0f, 20.0f, truckD - 2.0f);

    glColor3f(0.65f, 0.67f, 0.70f);
    DrawBox3DBounds(bedLeft + 218.0f, 110.0f, 0.0f, 5.0f, 8.0f, truckD);

    for (int side = -1; side <= 1; side += 2) {
        float wz = side * (truckD * 0.5f + 1.5f);
        for (int i = 0; i < 3; i++) {
            float wx = (i == 2) ? (bedLeft + 202.0f) : (bedLeft + 35.0f + i * 55.0f);
            glPushMatrix();
            glTranslatef(wx, 98.0f, wz);
            glColor3f(0.08f, 0.08f, 0.09f);
            glutSolidTorus(6.0, 12.0, 12, 20);
            glColor3f(0.72f, 0.74f, 0.78f);
            glScalef(1.0f, 1.0f, 0.45f);
            glutSolidSphere(7.5, 12, 12);
            glPopMatrix();
        }
    }

    for (int side = -1; side <= 1; side += 2) {
        float hz = side * 16.0f;
        if (weatherMode == WEATHER_NIGHT) glDisable(GL_LIGHTING);
        glPushMatrix();
        glTranslatef(bedLeft + 221.0f, 124.0f, hz);
        glColor3f(weatherMode == WEATHER_NIGHT ? 1.0f : 0.85f,
                  weatherMode == WEATHER_NIGHT ? 0.95f : 0.85f,
                  weatherMode == WEATHER_NIGHT ? 0.65f : 0.75f);
        glutSolidSphere(4.2, 10, 10);

        if (weatherMode == WEATHER_NIGHT) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glColor4f(1.0f, 0.94f, 0.55f, 0.22f);
            glRotatef(-90.0f, 0.0f, 1.0f, 0.0f);
            glRotatef(-8.0f, 1.0f, 0.0f, 0.0f);
            glTranslatef(0.0f, 0.0f, -110.0f);
            glutSolidCone(26.0, 110.0, 14, 2);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glEnable(GL_LIGHTING);
        }
        glPopMatrix();
    }

    // Truck exhaust smoke puffs when moving
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (int i = 0; i < MAX_EXHAUST; i++) {
        if (exhaustPuffs[i].life <= 0) continue;
        float a = (exhaustPuffs[i].life / 32.0f) * 0.40f;
        glColor4f(0.75f, 0.75f, 0.78f, a);
        glPushMatrix();
        glTranslatef(exhaustPuffs[i].x, exhaustPuffs[i].y, exhaustPuffs[i].z);
        glutSolidSphere(exhaustPuffs[i].r, 8, 8);
        glPopMatrix();
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void DrawDropReticle3D() {
    if (gameState != PLAYING) return;

    glDisable(GL_LIGHTING);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);

    if (carried >= 0) {
        float px, py;
        int status;
        ComputeDropPreview(&px, &py, &status);
        if (status == 0) glColor4f(0.15f, 0.95f, 0.35f, 0.50f);
        else if (status == 1) glColor4f(0.98f, 0.85f, 0.20f, 0.45f);
        else glColor4f(0.98f, 0.20f, 0.20f, 0.55f);

        DrawBox3D(px, py + 1.2f, 0.0f, BOX - 2.0f, 2.2f, BOX - 2.0f);
    } else if (falling < 0) {
        float hx = HookX();
        float sy = SurfaceY(hx, 22.0f);
        glColor4f(0.95f, 0.95f, 1.0f, 0.32f);
        DrawBox3D(hx, sy + 1.0f, 0.0f, 16.0f, 2.0f, 16.0f);
    }

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_LIGHTING);
}

void DrawBeveledCube(float x, float cy, float inset, float pad) {
    DrawBox3D(x, cy, 0.0f, BOX - inset, BOX - inset, BOX + pad);
    DrawBox3D(x, cy, 0.0f, BOX + pad, BOX - inset, BOX - inset);
    DrawBox3D(x, cy, 0.0f, BOX - inset, BOX + pad, BOX - inset);
}

void DrawSingleBoxMaterial(float x, float y, int mat, int weight) {
    float cy = y + BOX * 0.5f;

    if (mat == MAT_CARDBOARD) {
        SetSurfaceFinish(0.05f, 5.0f);
        glColor3f(0.76f, 0.57f, 0.34f);
        DrawBox3D(x, cy, 0.0f, BOX - 1.0f, BOX - 1.0f, BOX - 1.0f);
        glColor3f(0.60f, 0.43f, 0.23f);
        DrawBox3D(x, cy, 0.0f, BOX - 0.5f, 2.5f, BOX - 0.5f);
        glColor3f(0.92f, 0.82f, 0.58f);
        DrawBox3D(x, y + BOX - 2.0f, 0.0f, 10.0f, 4.5f, BOX + 0.6f);
        DrawBox3D(x, y + BOX - 7.0f, 0.0f, 10.0f, 12.0f, BOX + 0.6f);
    } else if (mat == MAT_WOOD) {
        SetSurfaceFinish(0.20f, 18.0f);
        glColor3f(0.42f, 0.25f, 0.11f);
        DrawBox3D(x, cy, 0.0f, BOX, BOX, BOX);
        glColor3f(0.68f, 0.45f, 0.23f);
        DrawBeveledCube(x, cy, 5.0f, 0.8f);
        glColor3f(0.46f, 0.28f, 0.12f);
        glPushMatrix();
        glTranslatef(x, cy, 0.0f);
        glRotatef(45.0f, 0.0f, 0.0f, 1.0f);
        DrawBox3D(0.0f, 0.0f, 0.0f, BOX * 1.1f, 5.0f, BOX + 1.4f);
        glPopMatrix();
    } else if (mat == MAT_STEEL) {
        SetSurfaceFinish(0.88f, 92.0f);
        glColor3f(0.22f, 0.25f, 0.30f);
        DrawBox3D(x, cy, 0.0f, BOX, BOX, BOX);
        glColor3f(0.54f, 0.60f, 0.68f);
        DrawBeveledCube(x, cy, 4.0f, 1.0f);
        glColor3f(0.95f, 0.72f, 0.10f);
        DrawBox3D(x, y + 6.0f, 0.0f, BOX + 1.4f, 4.0f, BOX + 1.4f);
    } else {
        SetSurfaceFinish(0.45f, 32.0f);
        glColor3f(0.76f, 0.65f, 0.45f);
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sz = -1; sz <= 1; sz += 2)
                DrawBox3D(x + sx * (BOX * 0.5f - 2.0f), cy, sz * (BOX * 0.5f - 2.0f), 4.0f, BOX, 4.0f);
            DrawBox3D(x, y + (sx > 0 ? BOX - 2.0f : 2.0f), 0.0f, BOX, 4.0f, BOX);
        }

        SetSurfaceFinish(0.98f, 115.0f);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glColor4f(0.58f, 0.88f, 0.99f, 0.46f);
        DrawBox3D(x, cy, 0.0f, BOX - 3.0f, BOX - 3.0f, BOX - 3.0f);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);

        glDisable(GL_LIGHTING);
        glColor3f(0.95f, 0.99f, 1.0f);
        glLineWidth(2.0f);
        glBegin(GL_LINES);
        glVertex3f(x - 12.0f, y + 10.0f, BOX * 0.5f + 0.5f);
        glVertex3f(x - 2.0f, y + 24.0f, BOX * 0.5f + 0.5f);
        glVertex3f(x + 2.0f, y + 16.0f, BOX * 0.5f + 0.5f);
        glVertex3f(x + 11.0f, y + 29.0f, BOX * 0.5f + 0.5f);
        glEnd();
        glLineWidth(1.0f);
        glEnable(GL_LIGHTING);
    }

    char t[12];
    glDisable(GL_LIGHTING);
    glColor3f(mat == MAT_STEEL ? 1.0f : 0.05f, mat == MAT_STEEL ? 1.0f : 0.05f, mat == MAT_STEEL ? 1.0f : 0.05f);
    const char tag = (mat == MAT_CARDBOARD) ? 'C' : (mat == MAT_WOOD ? 'W' : (mat == MAT_GLASS ? 'G' : 'S'));
    snprintf(t, sizeof(t), "%dt%c", weight, tag);
    if (camMode == CAM_TOP) DrawTextAt(x - 11.0f, y + BOX + 4.0f, 0.0f, t);
    else DrawTextAt(x - 11.0f, y + 14.0f, BOX * 0.5f + 2.5f, t);
    glEnable(GL_LIGHTING);
}

void DrawBoxes3D() {
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < boxCount; i++) {
            if (boxState[i] == SHATTERED) continue;
            int mat = levelMaterial[level][i];
            if ((pass == 0 && mat == MAT_GLASS) || (pass == 1 && mat != MAT_GLASS)) continue;
            float x = boxX[i], y = boxY[i];
            if (boxState[i] == CARRIED) { x = HookX(); y = HookY() - BOX; }
            DrawSingleBoxMaterial(x, y, mat, levelWeight[level][i]);
        }
    }
    SetSurfaceFinish(0.15f, 16.0f);
}

void DrawEffects3D() {
    // Glass shards
    SetSurfaceFinish(0.95f, 100.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (int i = 0; i < MAX_SHARDS; i++) {
        if (shards[i].life <= 0) continue;
        float alpha = shards[i].life / 65.0f;
        if (alpha > 0.75f) alpha = 0.75f;
        glColor4f(0.65f, 0.92f, 1.0f, alpha);
        glPushMatrix();
        glTranslatef(shards[i].x, shards[i].y, shards[i].z);
        glRotatef(shards[i].rx, 1.0f, 0.0f, 0.0f);
        glRotatef(shards[i].ry, 0.0f, 1.0f, 0.0f);
        glScalef(shards[i].size, shards[i].size * 0.25f, shards[i].size * 0.8f);
        glutSolidCube(1.0);
        glPopMatrix();
    }
    glDisable(GL_BLEND);
    SetSurfaceFinish(0.15f, 16.0f);

    // Sparkles & confetti
    glDisable(GL_LIGHTING);
    for (int i = 0; i < MAX_SPARKLES; i++) {
        if (sparkles[i].life <= 0) continue;
        glColor3f(sparkles[i].r, sparkles[i].g, sparkles[i].b);
        DrawBox3D(sparkles[i].x, sparkles[i].y, sparkles[i].z,
                  sparkles[i].size, sparkles[i].size, sparkles[i].size * 0.4f);
    }

    // Wind streaks
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (gameState == PLAYING && levelWind[level] > 0.0f) {
        glLineWidth(1.5f);
        glColor4f(0.95f, 0.98f, 1.0f, 0.35f);
        glBegin(GL_LINES);
        for (int i = 0; i < MAX_STREAKS; i++) {
            glVertex3f(windStreaks[i].x, windStreaks[i].y, windStreaks[i].z);
            glVertex3f(windStreaks[i].x + windStreaks[i].len, windStreaks[i].y, windStreaks[i].z);
        }
        glEnd();
        glLineWidth(1.0f);
    }

    // Rain at Night
    if (weatherMode == WEATHER_NIGHT) {
        glColor4f(0.68f, 0.80f, 0.98f, 0.38f);
        glBegin(GL_LINES);
        for (int i = 0; i < MAX_RAIN; i++) {
            glVertex3f(rainDrops[i].x, rainDrops[i].y, rainDrops[i].z);
            glVertex3f(rainDrops[i].x + 2.5f, rainDrops[i].y - 14.0f, rainDrops[i].z);
        }
        glEnd();
    }
    glDisable(GL_BLEND);

    // Floating score popups
    glDisable(GL_DEPTH_TEST);
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (popups[i].life <= 0) continue;
        glColor3f(popups[i].r, popups[i].g, popups[i].b);
        DrawTextAt(popups[i].x - 28.0f, popups[i].y, popups[i].z, popups[i].text);
    }
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
}

// ---------- 2D HUD & interactive buttons ----------
void DrawRect2D(float x, float y, float w, float h) {
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + w, y);
    glVertex2f(x + w, y + h);
    glVertex2f(x, y + h);
    glEnd();
}

void DrawText2D(float x, float y, const char* text) {
    glRasterPos2f(x, y);
    for (int i = 0; text[i] != '\0'; i++)
        glutBitmapCharacter(GLUT_BITMAP_HELVETICA_18, text[i]);
}

void DrawButton2D(float x, float y, float w, float h, const char* label, float r, float g, float b) {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(r, g, b, 0.88f);
    DrawRect2D(x, y, w, h);
    glDisable(GL_BLEND);
    glColor3f(1.0f, 1.0f, 1.0f);
    DrawText2D(x + 8.0f, y + 6.0f, label);
}

void DrawHUD() {
    char t[192];

    glDisable(GL_FOG);
    glDisable(GL_LIGHTING);
    glDisable(GL_DEPTH_TEST);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluOrtho2D(0.0, 800.0, 0.0, 600.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();

    if (gameState == TITLE) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glColor4f(0.05f, 0.08f, 0.16f, 0.88f);
        DrawRect2D(130.0f, 130.0f, 540.0f, 340.0f);
        glDisable(GL_BLEND);

        glColor3f(1.0f, 0.82f, 0.25f);
        DrawText2D(310.0f, 430.0f, "CARGO CRANE 3D");
        glColor3f(0.92f, 0.95f, 1.0f);
        DrawText2D(165.0f, 390.0f, "Materials: [C] Cardboard 1t   [W] Wood 2t   [S] Steel 3t");
        glColor3f(0.58f, 0.90f, 1.0f);
        DrawText2D(165.0f, 362.0f, "Fragile:   [G] Glass shatters if dropped hard or off-edge!");
        glColor3f(0.85f, 0.90f, 0.98f);
        DrawText2D(165.0f, 326.0f, "Move: Arrows   Grab/Drop: Space   Stabilize [B]: 3/lvl");
        DrawText2D(165.0f, 298.0f, "Cam [C]: Front/3D/Top   Sky [N]: Day/Sunset/Night   Mute [M]");
        DrawText2D(165.0f, 270.0f, "Levels 1-5: Press 1..5 (Truck moves in Levels 3, 4 & 5!)");

        DrawButton2D(300.0f, 180.0f, 200.0f, 38.0f, "  START GAME (Space)", 0.15f, 0.58f, 0.30f);
        return;
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.05f, 0.08f, 0.16f, 0.78f);
    DrawRect2D(0.0f, 536.0f, 800.0f, 64.0f);
    DrawRect2D(0.0f, 0.0f, 800.0f, 34.0f);
    glDisable(GL_BLEND);

    // Top row 1
    bool urgent = (gameState == PLAYING && timeLeft <= 10);
    glColor3f(1.0f, 1.0f, 1.0f);
    snprintf(t, sizeof(t), "LVL %d/%d   BOX %d/%d   DROP %d/%d   SCORE %d",
        level + 1, MAX_LEVELS, doneCount, boxCount, drops, MAX_DROPS, score);
    DrawText2D(14.0f, 577.0f, t);

    if (urgent) glColor3f(1.0f, 0.25f, 0.25f);
    else glColor3f(0.75f, 0.92f, 1.0f);
    snprintf(t, sizeof(t), "TIME %02d:%02d", timeLeft / 60, timeLeft % 60);
    DrawText2D(465.0f, 577.0f, t);

    if (combo > 0) glColor3f(0.35f, 1.0f, 0.55f);
    else glColor3f(0.70f, 0.75f, 0.85f);
    snprintf(t, sizeof(t), "COMBO x%d", combo);
    DrawText2D(595.0f, 577.0f, t);

    glColor3f(0.95f, 0.85f, 0.45f);
    snprintf(t, sizeof(t), "BEST %d", bestScore);
    DrawText2D(705.0f, 577.0f, t);

    // Top row 2: material readout + clickable pill buttons
    const char* matStr = carried >= 0 ? MATERIAL_LABELS[levelMaterial[level][carried]] : "-";
    glColor3f(0.88f, 0.92f, 0.99f);
    snprintf(t, sizeof(t), "Load:%dt(%s)", carried >= 0 ? levelWeight[level][carried] : 0, matStr);
    DrawText2D(14.0f, 546.0f, t);

    snprintf(t, sizeof(t), "Cam[C]:%s", CAM_PRESETS[camMode].label);
    DrawButton2D(205.0f, 541.0f, 140.0f, 25.0f, t, 0.18f, 0.34f, 0.58f);

    snprintf(t, sizeof(t), "Sky[N]:%s", WEATHER_LABELS[weatherMode]);
    DrawButton2D(353.0f, 541.0f, 132.0f, 25.0f, t, 0.52f, 0.34f, 0.18f);

    snprintf(t, sizeof(t), "Brake[B]:%d", brakeCharges);
    DrawButton2D(493.0f, 541.0f, 114.0f, 25.0f, t,
                 brakeCharges > 0 ? 0.18f : 0.25f, brakeCharges > 0 ? 0.48f : 0.25f, 0.32f);

    DrawButton2D(615.0f, 541.0f, 95.0f, 25.0f, soundMuted ? "Sfx[M]:OFF" : "Sfx[M]:ON",
                 soundMuted ? 0.45f : 0.20f, 0.30f, 0.45f);

    DrawButton2D(718.0f, 541.0f, 70.0f, 25.0f, paused ? "Play" : "Pause", 0.30f, 0.30f, 0.38f);

    // Bottom bar: instructions + clickable Level 1..5 pills
    glColor3f(0.90f, 0.94f, 1.0f);
    DrawText2D(12.0f, 10.0f, "Arrows:move  Space:grab/drop  R:reset");
    for (int i = 0; i < MAX_LEVELS; i++) {
        char lbl[8];
        snprintf(lbl, sizeof(lbl), "L%d", i + 1);
        bool active = (i == level);
        DrawButton2D(520.0f + i * 52.0f, 4.0f, 44.0f, 25.0f, lbl,
                     active ? 0.22f : 0.16f, active ? 0.58f : 0.22f, active ? 0.34f : 0.34f);
    }

    if (!paused && gameState == PLAYING) return;

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.06f, 0.10f, 0.22f, 0.92f);
    DrawRect2D(190.0f, 175.0f, 420.0f, 255.0f);
    glDisable(GL_BLEND);

    glColor3f(1.0f, 1.0f, 1.0f);
    if (paused) { DrawText2D(365.0f, 305.0f, "PAUSED"); return; }

    DrawText2D(330.0f, 396.0f, gameState == WIN ? "YOU WIN!" :
        gameState == LEVEL_DONE ? "LEVEL COMPLETE" : "GAME OVER");
    snprintf(t, sizeof(t), "Delivered: %d/%d", doneCount, boxCount);
    DrawText2D(235.0f, 356.0f, t);
    snprintf(t, sizeof(t), "Gentle: %d   Max Combo: x%d", gentleCount, maxCombo);
    DrawText2D(235.0f, 330.0f, t);
    snprintf(t, sizeof(t), "Drops: %d    Time left: %d s", drops, timeLeft);
    DrawText2D(235.0f, 304.0f, t);
    snprintf(t, sizeof(t), "Score: %d    Best: %d", score, bestScore);
    DrawText2D(235.0f, 278.0f, t);
    DrawButton2D(285.0f, 200.0f, 230.0f, 34.0f,
                 gameState == LEVEL_DONE ? " Next Level (Enter)" : "  Play Again (R)",
                 0.18f, 0.54f, 0.30f);
}

void OnDisplay() {
    SetupAtmosphereAndLights();
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    gluPerspective(45.0, (double)winW / (double)(winH > 0 ? winH : 1), 10.0, 3500.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    gluLookAt(camX, camY, camZ, lookX, lookY, lookZ, 0.0, 1.0, 0.0);

    DrawBackground3D();
    DrawCrane3D();
    DrawBarrier3D();
    DrawTruck3D();
    DrawDropReticle3D();
    DrawCableAndHook3D();
    DrawBoxes3D();
    DrawEffects3D();

    DrawHUD();

    glutSwapBuffers();
    UpdateGame();
    Sleep(20);
}

void OnReshape(int w, int h) {
    if (h <= 0) h = 1;
    winW = w;
    winH = h;
    glViewport(0, 0, w, h);
}

bool HitRect(float vx, float vy, float x, float y, float w, float h) {
    return vx >= x && vx <= x + w && vy >= y && vy <= y + h;
}

void OnMouse(int button, int state, int x, int y) {
    if (button != GLUT_LEFT_BUTTON || state != GLUT_DOWN) return;
    float vx = (float)x * 800.0f / (float)(winW > 0 ? winW : 1);
    float vy = (float)(winH - y) * 600.0f / (float)(winH > 0 ? winH : 1);

    if (gameState == TITLE) {
        if (HitRect(vx, vy, 300.0f, 180.0f, 200.0f, 38.0f)) NewGame(0);
        return;
    }

    // Top bar controls
    if (HitRect(vx, vy, 205.0f, 541.0f, 140.0f, 25.0f)) { camMode = (camMode + 1) % CAM_COUNT; return; }
    if (HitRect(vx, vy, 353.0f, 541.0f, 132.0f, 25.0f)) {
        weatherMode = (weatherMode + 1) % WEATHER_COUNT;
        manualWeather = true;
        return;
    }
    if (HitRect(vx, vy, 493.0f, 541.0f, 114.0f, 25.0f)) { ActivateBrake(); return; }
    if (HitRect(vx, vy, 615.0f, 541.0f, 95.0f, 25.0f)) { soundMuted = !soundMuted; return; }
    if (HitRect(vx, vy, 718.0f, 541.0f, 70.0f, 25.0f) && gameState == PLAYING) { paused = !paused; return; }

    // Bottom level buttons
    for (int i = 0; i < MAX_LEVELS; i++) {
        if (HitRect(vx, vy, 520.0f + i * 52.0f, 4.0f, 44.0f, 25.0f)) { NewGame(i); return; }
    }

    // Modal action button
    if (gameState != PLAYING && HitRect(vx, vy, 285.0f, 200.0f, 230.0f, 34.0f)) {
        if (gameState == LEVEL_DONE) LoadLevel(level + 1);
        else NewGame(0);
    }
}

// ---------- keyboard ----------
void OnKeyPress(unsigned char key, int x, int y) {
    if (key == 27) exit(0);
    if (gameState == TITLE) {
        if (key == ' ' || key == 13) NewGame(0);
        if (key >= '1' && key <= '0' + MAX_LEVELS) NewGame(key - '1');
        return;
    }
    if (key == 'r' || key == 'R') NewGame(0);
    if (key == 'c' || key == 'C') camMode = (camMode + 1) % CAM_COUNT;
    if (key == 'n' || key == 'N') {
        weatherMode = (weatherMode + 1) % WEATHER_COUNT;
        manualWeather = true;
    }
    if (key == 'b' || key == 'B') ActivateBrake();
    if (key == 'm' || key == 'M') soundMuted = !soundMuted;
    if (key >= '1' && key <= '0' + MAX_LEVELS) NewGame(key - '1');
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
    case GLUT_KEY_LEFT:  targetX = trolleyX - 30.0f; break;
    case GLUT_KEY_RIGHT: targetX = trolleyX + 30.0f; break;
    case GLUT_KEY_DOWN:  cableLen += 6.0f; break;
    case GLUT_KEY_UP:    cableLen -= 6.0f; break;
    }
    if (targetX < 100.0f) targetX = 100.0f;
    if (targetX > 690.0f) targetX = 690.0f;
    if (cableLen < 40.0f) cableLen = 40.0f;
    if (cableLen > 420.0f) cableLen = 420.0f;
}

// ---------- initialisation ----------
void InitGraphics(int argc, char* argv[]) {
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGBA | GLUT_DEPTH);
    glutInitWindowPosition(100, 100);
    glutInitWindowSize(800, 600);
    glutCreateWindow("Cargo Crane 3D");

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_COLOR_MATERIAL);
    glEnable(GL_NORMALIZE);
    glShadeModel(GL_SMOOTH);

    glutDisplayFunc(OnDisplay);
    glutIdleFunc(OnDisplay);
    glutReshapeFunc(OnReshape);
    glutMouseFunc(OnMouse);
    glutKeyboardFunc(OnKeyPress);
    glutSpecialFunc(OnSpecialKeyPress);
    glutMainLoop();
}

int main(int argc, char* argv[]) {
    InitSounds();
    InitEffects();
    LoadLevel(0);
    gameState = TITLE;
    InitGraphics(argc, argv);
    return 0;
}
