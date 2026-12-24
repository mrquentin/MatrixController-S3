#include "RestartPolicy.h"

namespace RestartPolicy {
    bool keepJoining(const uint32_t startedMs, const uint32_t now, const bool rejected, const bool onProbation) {
        const uint32_t triedForMs = now - startedMs;
        if (onProbation) return triedForMs < HealthyAfterMs;
        return !rejected && triedForMs < JoinTimeoutMs;
    }

    bool leaveSetupMode(const bool networkSaved, const bool phoneJoined, const uint32_t lastJoinedMs,
                        const uint32_t lastUsedMs, const uint32_t now) {
        if (!networkSaved) return false;
        if (!phoneJoined && now - lastJoinedMs >= SetupIdleMs) return true;
        return now - lastUsedMs >= PortalUnusedMs;
    }

    RestartStep restartStep(const uint32_t restartAtMs, const bool onProbation, const bool updateRunning,
                            const uint32_t updateEndedMs, const uint32_t now) {
        if (restartAtMs == 0 || onProbation || updateRunning) return RestartStep::Wait;
        const bool due = static_cast<int32_t>(now - restartAtMs) >= 0;
        return due && now - updateEndedMs >= UpdateAnswerDelayMs ? RestartStep::Restart : RestartStep::Announce;
    }
}
