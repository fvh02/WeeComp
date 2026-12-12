// WiiRecomp: Tonausgang für tvOS über eine RemoteIO-AudioUnit
#pragma once

#include "AudioCommon/SoundStream.h"

#define BACKEND_AUDIOUNIT "AudioUnit"

class AudioUnitStream final : public SoundStream
{
public:
  ~AudioUnitStream() override;
  static bool IsValid() { return true; }
  bool Init() override;
  bool SetRunning(bool running) override;
  void SetVolume(int volume) override;

  void* m_unit = nullptr;  // AudioComponentInstance
  float m_volume = 1.0f;
};
