// SdpGenerator.c normally reads these globals from a running Moonlight client.
// Supply an isolated, single-threaded fixture without the network or decoders.
#include <moonlight-common-c/src/Limelight-internal.h>
#include "moonlight_sdp.h"

int AppVersionQuad[4] = {7, 1, 431, -1};
AUDIO_RENDERER_CALLBACKS AudioCallbacks;
CONNECTION_LISTENER_CALLBACKS ListenerCallbacks;
DECODER_RENDERER_CALLBACKS VideoCallbacks;
int NegotiatedVideoFormat = VIDEO_FORMAT_H264;
struct sockaddr_storage RemoteAddr = {.ss_family = AF_INET};
uint16_t RtspPortNumber = 48010;
uint16_t VideoPortNumber = 47998;
bool HighQualitySurroundSupported;
bool HighQualitySurroundEnabled;
bool AudioEncryptionEnabled;
int AudioPacketDuration;
uint32_t EncryptionFeaturesEnabled;
uint32_t EncryptionFeaturesRequested;
uint32_t EncryptionFeaturesSupported;
STREAM_CONFIGURATION StreamConfig;

bool PltSafeStrcpy(char *dest, size_t capacity, const char *source) {
  const size_t length = strlen(source);
  if (length >= capacity) {
    return false;
  }
  memcpy(dest, source, length + 1);
  return true;
}

void addrToUrlSafeString(struct sockaddr_storage *addr, char *dest, size_t capacity) {
  (void) addr;
  PltSafeStrcpy(dest, capacity, "192.168.1.55");
}

bool isReferenceFrameInvalidationSupportedByDecoder(void) {
  return false;
}

char *generate_moonlight_sdp(uint32_t supported, uint32_t requested, uint32_t preference, int *length) {
  // The generator mutates packet size and encryption state during each call.
  StreamConfig = (STREAM_CONFIGURATION) {
    .width = 1920,
    .height = 1080,
    .fps = 60,
    .bitrate = 12000,
    .packetSize = 1392,
    .streamingRemotely = STREAM_CFG_LOCAL,
    .audioConfiguration = AUDIO_CONFIGURATION_STEREO,
    .encryptionFlags = preference,
  };
  EncryptionFeaturesSupported = supported;
  EncryptionFeaturesRequested = requested;
  EncryptionFeaturesEnabled = 0;
  AudioEncryptionEnabled = false;
  HighQualitySurroundEnabled = false;
  AudioPacketDuration = 0;
  return getSdpPayloadForStreamConfig(14, length);
}
