#pragma once

#include <functional>
#include <memory>

class QString;

namespace MacMicrophone {
class Recorder;
struct RecorderDeleter {
    void operator()(Recorder *recorder) const;
};
using RecorderPtr = std::unique_ptr<Recorder, RecorderDeleter>;

void requestPermission(std::function<void(bool)> completion);
RecorderPtr open(const QString &path);
bool resume(Recorder &recorder);
void pause(Recorder &recorder);
bool isRecording(const Recorder &recorder);
bool hasSamples(const QString &path);
}
