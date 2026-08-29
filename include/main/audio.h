#ifndef AUDIO_H
#define AUDIO_H

#include "raylib.h"

class AudioManager {
    Sound moveSound;
    Sound captureSound;
    Sound quantumEnterSound;
    Sound quantumCollapseSound;
    Sound checkSound;
    Sound checkmateSound;
    Sound missSound;
    Sound buttonClickSound;
    Sound moveInvalidSound;
    float volume = 1.0f;

    Sound loadSound(const char* path);

public:
    AudioManager();
    ~AudioManager();
    void init();

    void playMove();
    void playCapture();
    // First-ever split of a piece.
    void playQuantumEnter();
    // Re-splitting an existing branch — same asset, pitched up so it reads
    // as "this branch split again" rather than "a new piece went quantum".
    void playQuantumResplit();
    void playQuantumCollapse();
    void playCheck();
    void playCheckmate();
    void playMiss();
    void playButtonClick();
    void playMoveInvalid();

    void setVolume(float vol);
};

#endif
