// ABOUTME: Decides when the device has WiFi on: on demand only, or also by schedule for the backup.
// ABOUTME: Pure logic with no I/O. The UI task asks it on every tick and gives it the events.
#pragma once

#include <cstdint>

// The policy of the WiFi connection.
// Mode Off: the device connects only for a request (Sync now, an AI command, the WiFi
// settings, the sync before a power off). The request holds the connection until it
// releases it.
// Mode Auto: the device also connects by itself when a backup waits, at most every 30
// minutes. An automatic attempt that fails makes the next one wait longer: 30 minutes,
// 1 hour, 2 hours; then the device makes no automatic attempt until the next boot.
// A connection without work ends after a grace period.
class WiFiPolicy {
public:
    enum class Mode : uint8_t { Off, Auto };
    // A request that holds the connection until the owner releases it
    enum class Holder : uint8_t { SyncNow, AiRequest, Settings, PowerOff, BeforeSleep };
    static constexpr int kHolderCount = 5;

    // The shortest time between two automatic starts
    static constexpr int64_t kMinIntervalMs = 30LL * 60 * 1000;
    // The wait after the first, second, and third failed automatic attempt
    static constexpr int64_t kBackoffMs[3] = {30LL * 60 * 1000, 60LL * 60 * 1000, 120LL * 60 * 1000};
    // A connection that has no work ends after this time
    static constexpr int64_t kGraceMs = 20 * 1000;
    // A start that does not connect in this time is a failed attempt
    static constexpr int64_t kStartTimeoutMs = 60 * 1000;

    void setMode(Mode mode);
    Mode mode() const { return mode_; }

    // True when the backup is on and has a target. Without it, Auto has no work.
    void setBackupUsable(bool usable) { backup_usable_ = usable; }

    // A request needs the connection. The connection stays on until `release`.
    void hold(Holder holder);
    void release(Holder holder);
    bool held(Holder holder) const;
    // True while at least one request holds the connection
    bool hasHolder() const { return anyHolder(); }

    // True when the policy wants the WiFi on. `backup_pending`: the queue of the backup
    // has work. The caller starts the WiFi, then calls `onStart`.
    bool wantConnection(int64_t now_ms, bool backup_pending) const;

    // True when the policy wants the WiFi off: a holder released and no work is left, or an
    // automatic attempt failed (the WiFi manager would try again on its own), or a start
    // without a holder did not connect in time.
    bool wantStop(int64_t now_ms, bool backup_pending);

    // The WiFi manager started. `automatic` is true when the policy asked for the start.
    void onStart(int64_t now_ms, bool automatic);
    // The device has an IP address
    void onConnected(int64_t now_ms);
    // A connection attempt failed: no known network, or the network refused the device
    void onAttemptFailed(int64_t now_ms);
    // The WiFi manager stopped
    void onStopped();

    // Milliseconds until the next automatic attempt, or -1 when none is due
    int64_t nextAutomaticMs(int64_t now_ms, bool backup_pending) const;

    // True when the policy makes no automatic attempt until the next boot
    bool gaveUp() const { return failures_ > 3; }

private:
    bool anyHolder() const;
    bool automaticAllowed(int64_t now_ms) const;

    bool holder_[kHolderCount] = {};
    Mode mode_ = Mode::Off;
    bool backup_usable_ = false;
    bool starting_ = false;
    bool start_automatic_ = false;
    // The automatic attempt that runs failed: the WiFi must stop, then the wait applies
    bool auto_failed_ = false;
    int64_t start_ms_ = 0;
    bool connected_ = false;
    int64_t connected_ms_ = 0;
    int64_t last_work_ms_ = 0;
    // Time of the last automatic start. Negative: none since the boot.
    int64_t last_auto_start_ms_ = -1;
    // Failed automatic attempts since the last success
    int failures_ = 0;
    // Automatic attempts wait until this time
    int64_t not_before_ms_ = 0;
};
