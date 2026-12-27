// Plays the game's own samples through libasnd.
#ifndef WIISOUND_H
#define WIISOUND_H

#include <string>
#include <vector>

namespace WiiSound
{
    // Loudness and pitch of an engine sample against engine speed, one value per 1000 rpm.
    struct Curve
    {
        std::vector<float> pitch, volume;
    };

    enum Effect { Ready, Set, Go, Crash, BigCrash, MenuMove, MenuPick, EffectCount };

    // One car, as heard from the player's seat.
    struct Car
    {
        float rpm;
        float distance;
        float pan;      // -1 left, 1 right
    };

    struct Player
    {
        float rpm;
        int surface;    // sample 0..6, 7 for rolling, -1 for none
        float surfaceVolume, surfacePitch;
    };

    void init();
    void play(Effect effect, float volume = 1.0f);
    void playSurfaceHit(int sample, float volume);

    // Folders under data, such as "cars/feral max".
    void startRace(const std::string& playerCar, const Curve curves[3], const std::vector<std::string>& otherCars);
    void update(const Player& player, const std::vector<Car>& others);
    void setPaused(bool paused);
    void stopRace();
}

#endif
