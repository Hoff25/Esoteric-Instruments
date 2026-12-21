#pragma once

// A deterministic stand-in for the Windows endpoint. Only the test harness
// injects this type. Closing the window must release the active callback.
namespace desktop {
struct DeviceTrace {
    AudioIODeviceCallback* callback = nullptr;
    BigInteger in, out;
    String selectedInput;
    int opened = 0, closed = 0, stopped = 0;
};
class VirtualDevice final : public AudioIODevice {
    DeviceTrace& trace;
public:
    explicit VirtualDevice(DeviceTrace& t) : AudioIODevice("test","offline"), trace(t) {}
    StringArray getOutputChannelNames() override { return {"Left","Right"}; }
    StringArray getInputChannelNames() override { return {"Left","Right"}; }
    Array<double> getAvailableSampleRates() override { return {48000.}; }
    Array<int> getAvailableBufferSizes() override { return {64}; }
    int getDefaultBufferSize() override { return 64; }
    String open(const BigInteger& in,const BigInteger& out,double,int) override {
        trace.in=in; trace.out=out; ++trace.opened;
        return {};
    }
    void close() override { ++trace.closed; }
    bool isOpen() override { return trace.opened>trace.closed; }
    void start(AudioIODeviceCallback* cb) override {
        trace.callback=cb;
        cb->audioDeviceAboutToStart(this);
    }
    void stop() override {
        if(trace.callback) trace.callback->audioDeviceStopped();
        trace.callback=nullptr;
        ++trace.stopped;
    }
    bool isPlaying() override { return trace.callback!=nullptr; }
    String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 64; }
    double getCurrentSampleRate() override { return 48000; }
    int getCurrentBitDepth() override { return 32; }
    BigInteger getActiveOutputChannels() const override { return trace.out; }
    BigInteger getActiveInputChannels() const override { return trace.in; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};

class VirtualType final : public AudioIODeviceType {
    DeviceTrace& trace;
public:
    explicit VirtualType(DeviceTrace& t) : AudioIODeviceType("offline"), trace(t) {}
    void scanForDevices() override {}
    StringArray getDeviceNames(bool inputNames) const override { return {inputNames ? "Fake input" : "Fake output"}; }
    int getDefaultDeviceIndex(bool) const override { return 0; }
    int getIndexOfDevice(AudioIODevice*,bool) const override { return 0; }
    bool hasSeparateInputsAndOutputs() const override { return true; }
    AudioIODevice* createDevice(const String& out,const String& in) override {
        trace.selectedInput = in;
        return out=="Fake output" ? new VirtualDevice(trace) : nullptr;
    }
};
} // namespace desktop
