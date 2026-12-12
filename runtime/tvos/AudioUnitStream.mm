// WiiRecomp: Tonausgang für tvOS über eine RemoteIO-AudioUnit (48 kHz, Stereo, 16 Bit)
#include "Core/WiiRecomp/tvos/AudioUnitStream.h"

#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>

static OSStatus Render(void* ref, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32,
                       UInt32 frames, AudioBufferList* data)
{
  auto* self = static_cast<AudioUnitStream*>(ref);
  s16* out = static_cast<s16*>(data->mBuffers[0].mData);
  self->GetMixer()->Mix(out, frames);
  if (self->m_volume < 0.999f)
  {
    for (UInt32 i = 0; i < frames * 2; ++i)
      out[i] = s16(out[i] * self->m_volume);
  }
  return noErr;
}

bool AudioUnitStream::Init()
{
  AVAudioSession* session = [AVAudioSession sharedInstance];
  [session setCategory:AVAudioSessionCategoryPlayback error:nil];
  [session setPreferredSampleRate:48000 error:nil];
  [session setActive:YES error:nil];

  AudioComponentDescription desc{};
  desc.componentType = kAudioUnitType_Output;
  desc.componentSubType = kAudioUnitSubType_RemoteIO;
  desc.componentManufacturer = kAudioUnitManufacturer_Apple;
  AudioComponent comp = AudioComponentFindNext(nullptr, &desc);
  AudioComponentInstance unit = nullptr;
  if (!comp || AudioComponentInstanceNew(comp, &unit) != noErr)
    return false;

  AudioStreamBasicDescription fmt{};
  fmt.mSampleRate = 48000;
  fmt.mFormatID = kAudioFormatLinearPCM;
  fmt.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
  fmt.mChannelsPerFrame = 2;
  fmt.mBitsPerChannel = 16;
  fmt.mFramesPerPacket = 1;
  fmt.mBytesPerFrame = 4;
  fmt.mBytesPerPacket = 4;
  AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &fmt,
                       sizeof(fmt));
  AURenderCallbackStruct cb{Render, this};
  AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb,
                       sizeof(cb));
  if (AudioUnitInitialize(unit) != noErr)
  {
    AudioComponentInstanceDispose(unit);
    return false;
  }
  m_unit = unit;
  return true;
}

bool AudioUnitStream::SetRunning(bool running)
{
  if (!m_unit)
    return false;
  auto unit = static_cast<AudioComponentInstance>(m_unit);
  return (running ? AudioOutputUnitStart(unit) : AudioOutputUnitStop(unit)) == noErr;
}

void AudioUnitStream::SetVolume(int volume)
{
  m_volume = volume / 100.0f;
}

AudioUnitStream::~AudioUnitStream()
{
  if (m_unit)
  {
    auto unit = static_cast<AudioComponentInstance>(m_unit);
    AudioOutputUnitStop(unit);
    AudioUnitUninitialize(unit);
    AudioComponentInstanceDispose(unit);
  }
}
