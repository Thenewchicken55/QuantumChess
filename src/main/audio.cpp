#include "audio.h"
#include "paths.h"
#include <string>

AudioManager::AudioManager() {}

void AudioManager::init() {
    const std::string prefix = getAssetsDir();
    moveSound = loadSound((prefix + "move.wav").c_str());
    captureSound = loadSound((prefix + "capture.wav").c_str());
    quantumEnterSound = loadSound((prefix + "quantum_enter.wav").c_str());
    quantumCollapseSound = loadSound((prefix + "quantum_collapse.wav").c_str());
    checkSound = loadSound((prefix + "check.wav").c_str());
    checkmateSound = loadSound((prefix + "checkmate.wav").c_str());
    missSound = loadSound((prefix + "miss.wav").c_str());
    buttonClickSound = loadSound((prefix + "button_click.wav").c_str());
    moveInvalidSound = loadSound((prefix + "move_invalid.wav").c_str());
}

AudioManager::~AudioManager() {
    UnloadSound(moveSound);
    UnloadSound(captureSound);
    UnloadSound(quantumEnterSound);
    UnloadSound(quantumCollapseSound);
    UnloadSound(checkSound);
    UnloadSound(checkmateSound);
    UnloadSound(missSound);
    UnloadSound(buttonClickSound);
    UnloadSound(moveInvalidSound);
}

Sound AudioManager::loadSound(const char* path) {
    Sound s = LoadSound(path);
    return s;
}

void AudioManager::playMove()           { PlaySound(moveSound); }
void AudioManager::playCapture()        { PlaySound(captureSound); }
void AudioManager::playQuantumEnter()   { SetSoundPitch(quantumEnterSound, 1.0f); PlaySound(quantumEnterSound); }
void AudioManager::playQuantumResplit() { SetSoundPitch(quantumEnterSound, 1.15f); PlaySound(quantumEnterSound); }
void AudioManager::playQuantumCollapse(){ PlaySound(quantumCollapseSound); }
void AudioManager::playCheck()          { PlaySound(checkSound); }
void AudioManager::playCheckmate()      { PlaySound(checkmateSound); }
void AudioManager::playMiss()           { PlaySound(missSound); }
void AudioManager::playButtonClick()    { PlaySound(buttonClickSound); }
void AudioManager::playMoveInvalid()    { PlaySound(moveInvalidSound); }

void AudioManager::setVolume(float vol) {
    volume = vol;
    SetSoundVolume(moveSound, volume);
    SetSoundVolume(captureSound, volume);
    SetSoundVolume(quantumEnterSound, volume);
    SetSoundVolume(quantumCollapseSound, volume);
    SetSoundVolume(checkSound, volume);
    SetSoundVolume(checkmateSound, volume);
    SetSoundVolume(missSound, volume);
    SetSoundVolume(buttonClickSound, volume);
    SetSoundVolume(moveInvalidSound, volume);
}
