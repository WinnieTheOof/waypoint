#include "microphone.h"

#import <AVFoundation/AVFoundation.h>

#include <QCoreApplication>
#include <QString>

namespace MacMicrophone {
class Recorder {
public:
    AVAudioRecorder *audio;
};

void RecorderDeleter::operator()(Recorder *recorder) const {
    [recorder->audio stop];
    delete recorder;
}

RecorderPtr open(const QString &path) {
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:path.toNSString()];
        NSDictionary *settings = @{
            AVFormatIDKey: @(kAudioFormatLinearPCM),
            AVSampleRateKey: @16000,
            AVNumberOfChannelsKey: @1,
            AVLinearPCMBitDepthKey: @16,
            AVLinearPCMIsFloatKey: @NO,
            AVLinearPCMIsBigEndianKey: @NO
        };
        AVAudioRecorder *audio = [[AVAudioRecorder alloc] initWithURL:url settings:settings error:nullptr];
        if (!audio || ![audio prepareToRecord] || ![audio record])
            return {};
        return RecorderPtr(new Recorder{audio});
    }
}

bool resume(Recorder &recorder) {
    return [recorder.audio record];
}

void pause(Recorder &recorder) {
    [recorder.audio pause];
}

bool isRecording(const Recorder &recorder) {
    return recorder.audio.isRecording;
}

bool hasSamples(const QString &path) {
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:path.toNSString()];
        AVAudioFile *file = [[AVAudioFile alloc] initForReading:url error:nullptr];
        return file.length > 0;
    }
}

void requestPermission(std::function<void(bool)> completion) {
    const auto status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
    if (status != AVAuthorizationStatusNotDetermined) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [completion, status] {
            completion(status == AVAuthorizationStatusAuthorized);
        }, Qt::QueuedConnection);
        return;
    }
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [completion, granted] {
            completion(granted);
        }, Qt::QueuedConnection);
    }];
}
}
