#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <directxmath.h>
#include "CutsceneParser.h"
#include "CutsceneNav.h"
#include "LandscapeRenderer.h"
#include "ThingEditor.h"
#include "WorldAnimPlayer.h"
#include "EnvironmentSystem.h"

namespace WorldEditor {

struct CreatureAnimAction {
    std::string logicalOrBankName;
    int loopCount = 1;            // -1 = infinite loop, 1 = once, N = N loops
    bool stayOnLastFrame = false;
    bool useMovement = false;     // root translation + rotation (PlayCombatAnim or PlayLoopingAnim move=true)
    bool usePhysics = true;       // clamp root motion against .lev nav quadtree
    bool isCombatAnim = false;
    bool allowLook = false;
};

enum class EScriptActionKind {
    MoveTo,
    FollowRoute,
    FollowThing,
    PlayAnim
};

// Mirrors retail Fable CTCScriptedControl FIFO actions (tc_scripted_control.cpp)
struct ScriptedActorAction {
    EScriptActionKind kind = EScriptActionKind::MoveTo;
    bool activated = false;

    // MoveTo / FollowRoute / FollowThing fields
    DirectX::XMFLOAT3 targetWorld = {};
    int targetThingIdx = -1;
    float stopRange = 0.3f;
    std::string moveKind = "WALK"; // "WALK", "RUN", "SNEAK"
    bool avoidDynamic = true;      // args[4]: creature-to-creature avoidance ONLY (static .lev nav is ALWAYS on!)
    bool walkOnGrass = false;      // args[5]: IgnorePathPreferability
    bool faceMovement = true;      // args[6]
    int faceAfterArriveIdx = -1;
    std::vector<NavWaypoint> precomputedRoute;

    // PlayAnim / PlayCombatAnim / PlayLoopingAnim fields
    CreatureAnimAction anim;
    bool addAsQueuedCreatureAction = false;
    bool waitForAnimFinish = true; // retail Fable default = true (dene_scripting_tools.cpp:1239)
    bool dispatched = false;
};

struct CutsceneActorState {
    int thingIdx = -1;
    std::string alias;
    bool isCreature = true;

    // Speeds (m/s, converted from Fable's m/frame @ 15Hz or derived from ST_WALK/ST_JOG/ST_RUN MovementVector)
    float defaultWalkSpeed = 1.6f;
    float defaultJogSpeed = 3.2f;
    float defaultRunSpeed = 4.8f;
    float walkSpeed = 1.6f;
    float runSpeed = 4.8f;
    float animMoveCycleMetres = 0.0f; // >0 => advance locomotion animation by distance moved (ANIM_UPDATE_FROM_DIST)
    float navRadius = 0.45f;
    float minPathCost = 1.0f;
    float maxPathCost = 2.0f;
    bool collidable = true;
    bool gravityEnabled = true;

    // Layer 1: Retail Fable CTCScriptedControl FIFO action queue
    std::deque<ScriptedActorAction> scriptQueue;

    // Active locomotion movement state (driven by front MoveTo / FollowRoute / FollowThing action)
    bool moving = false;
    bool sliding = false;
    bool faceMovement = true;
    bool avoidDynamic = true;
    bool walkOnGrass = false;
    float moveStopRange = 0.3f;
    DirectX::XMFLOAT3 moveStartWorld = {};
    DirectX::XMFLOAT3 moveTargetWorld = {};
    int moveTargetThingIdx = -1;
    std::string moveKind = "WALK";
    std::vector<NavWaypoint> waypoints;
    size_t currentWaypointIdx = 0;
    float moveSpeed = 1.6f;
    float lastFrameMoveDist = 0.0f;
    float repathTimer = 0.0f;
    float slideElapsed = 0.0f;
    float slideDuration = 1.0f;
    float slideStartYaw = 0.0f;
    float slideYawDelta = 0.0f;
    bool slideRotate = true;
    int faceAfterArriveIdx = -1;

    // Continuous FollowThing state
    bool followingThing = false;
    int followTargetIdx = -1;
    float followRange = 1.2f;

    // Mode group override (.SetBound -> HANDS_BOUND, .SetScared -> SCARED, .SetDrunk -> DRUNK)
    std::string locomotionGroupOverride;

    // Facing / Look-at / Smooth Turn
    bool lookAtThing = false;
    int lookTargetThingIdx = -1;
    bool lookAtCamera = false;
    bool smoothTurnActive = false;
    float targetYawRad = 0.0f;

    // Layer 2: Creature Action Slot + Creature Queued Anim List (CThingCreatureBase)
    bool hasCreatureAnim = false;
    CreatureAnimAction activeCreatureAnim;
    std::deque<CreatureAnimAction> creatureAnimQueue;
    bool holdingLastFrame = false;

    // Active skeletal pose evaluation & smooth cross-fade blending (shared by CreatureAction, Locomotion, Idle)
    bool animActive = false;
    bool animLooping = true;
    bool isLocomotionAnim = false;
    bool isIdleAnim = false;
    bool idleLookupFailed = false;
    int remainingLoops = 1; // -1 = infinite
    std::string animLogicalKey;
    std::string animPreferredGroup;
    std::string animBankName;
    int animEntryIdx = -1;
    C3DAnimationInfo animData;
    int animType = 6;
    float animTime = 0.0f;
    float animDuration = 1.0f;
    float animSpeedScale = 1.0f;

    // Previous pose snapshot for smooth cross-fading (matches Fable TransTime 3..7 frames @ 15Hz)
    bool hasPrevAnim = false;
    C3DAnimationInfo prevAnimData;
    int prevAnimType = 6;
    float prevAnimTime = 0.0f;
    bool prevAnimLooping = true;
    float blendElapsed = 0.0f;
    float blendDuration = 0.0f;

    // Held prop attachments (HoldInHand / PutInHeroHands)
    int rightHandThingIdx = -1;
    int leftHandThingIdx = -1;

    bool IsPerformingScriptTask() const {
        if (!scriptQueue.empty() || sliding) return true;
        if (hasCreatureAnim && remainingLoops != -1) return true;
        return !creatureAnimQueue.empty();
    }
};

struct SavedThingState {
    DirectX::XMFLOAT3 posFable;
    DirectX::XMFLOAT3 fwdFable;
    DirectX::XMFLOAT3 upFable;
    std::string defType;
    bool hadAppearanceMorph = false;
    std::string appearanceSeedVal;
};

struct CutsceneConversationLine {
    int speakerIdx = -1;
    int listenerIdx = -1;
    std::string textTag;
    ETextGroupSelect groupSelect = ETextGroupSelect::None;
    bool displayOverFade = false;
};

struct CutsceneDummyParticleLink {
    std::string runtimeTag;
    int thingIdx = -1;
    std::string dummyName;
};

struct CutscenePendingQuestion {
    bool active = false;
    std::string questionText;
    std::string reply0Text = "Yes";
    std::string reply1Text = "No";
};

struct CutscenePendingGameInfo {
    bool active = false;
    std::string text;
};

class CutscenePlayer {
public:
    enum class EState { Stopped, Playing, Paused };

    EState state = EState::Stopped;
    bool cameraOverride = true; // true = Cutscene Camera, false = Free Cam (Debug)
    bool showDebugPaths = false;
    float playbackSpeed = 1.0f;
    float viewportAspect = 16.0f / 9.0f;

    // Timeline / Progress
    int currentMacroIdx = 0;
    int currentEditorLine = -1;
    float elapsedSec = 0.0f;
    std::string lastExecutedCmd;
    std::string statusMessage;

    // Cinematic overlays
    bool letterboxActive = false;
    float fadeAlpha = 0.0f;       // 0 = clear, 1 = fully faded
    float fadeStartAlpha = 0.0f;
    float fadeTargetAlpha = 0.0f;
    float fadeDuration = 0.5f;
    float fadeElapsed = 0.0f;
    float fadeOutHoldInDuration = 0.5f; // Stored fade-in time from FadeOut fOut, fIn
    bool fadeAutoReturn = false;        // True for colored FadeOut (white/red/fire) that auto-fades back in
    bool fadeLocked = false;            // True for FadeScreenOutUntilNextCallToFadeScreenIn
    DirectX::XMFLOAT3 fadeColor = { 0.0f, 0.0f, 0.0f };

    // Screen filter transition (drives real DX11 PostProcessRenderer::ApplyColourFilter!)
    ScreenColourFilterSettings savedColourFilter;
    bool hasSavedColourFilter = false;
    bool filterAnimating = false;
    float filterElapsed = 0.0f;
    float filterDuration = 0.5f;
    ScreenColourFilterSettings filterStart;
    ScreenColourFilterSettings filterTarget;

    // Subtitle & Screen Title state (resolved from Data/Lang/<Lang>/text.big)
    std::string activeSubtitle;
    float subtitleTimer = 0.0f;
    bool displaySubtitlesOverFades = false;
    std::string screenTitleText;
    float screenTitleTimer = 0.0f;

    // Debug camera overlay & interactive prompts
    bool debugCameraOverlay = false;
    std::string activeCameraName;
    CutscenePendingQuestion pendingQuestion;
    CutscenePendingGameInfo pendingGameInfo;
    std::string waitingFlagName;
    bool waitingFlagExpected = true;

    // Camera Shake
    float shakeTimer = 0.0f;
    float shakeTotalDuration = 0.5f;
    float shakeStrength = 0.0f;

    // Cutscene theme override & exact linear transition handshake with WorldEditorUI
    bool themeOverrideActive = false;
    float themeTransitionTime = 0.0f;
    bool hasPendingThemeTransition = false;
    bool ConsumePendingThemeTransition(float& outDuration) {
        if (!hasPendingThemeTransition) return false;
        outDuration = themeTransitionTime;
        hasPendingThemeTransition = false;
        return true;
    }

    // Saved editor state restored on Stop
    bool hasSavedCamera = false;
    DirectX::XMFLOAT3 savedCamPos = {};
    float savedCamYaw = 0.0f, savedCamPitch = 0.0f, savedCamFov = 45.0f, savedCamRoll = 0.0f;
    float savedTimeOfDay = 12.0f;
    int savedEnvThemeIdx = 0;

    bool IsPlaying() const { return state == EState::Playing; }
    bool IsActive() const { return state != EState::Stopped; }
    bool IsWaitingForUserPrompt() const { return pendingQuestion.active || pendingGameInfo.active; }

    void AnswerQuestion(int choice) {
        if (!pendingQuestion.active) return;
        pendingQuestion.active = false;
        answeredQuestion_ = true;
        const auto& branch = (choice == 0) ? activeEntry_.answer0 : activeEntry_.answer1;
        if (!branch.empty()) {
            activeMacroList_ = branch;
            currentMacroIdx = 0;
        }
    }

    void DismissGameInfo() {
        pendingGameInfo.active = false;
    }

    void ForceSatisfyWaitingFlag() {
        if (!waitingFlagName.empty()) {
            flags_[waitingFlagName] = waitingFlagExpected;
            waitingFlagName.clear();
        }
    }

    struct DebugActorPath {
        std::string alias;
        std::string stateLabel;
        std::string animName;
        float speedMps = 0.0f;
        size_t queueDepth = 0;
        DirectX::XMFLOAT3 actorPosDX;
        std::vector<DirectX::XMFLOAT3> waypointsDX;
        size_t currentIdx = 0;
    };

    std::vector<DebugActorPath> GetActiveActorPaths(const LandscapeRenderer& renderer) const {
        std::vector<DebugActorPath> out;
        const auto& things = renderer.GetObjects().GetThings();
        for (const auto& kv : actorStates_) {
            const auto& st = kv.second;
            if (st.thingIdx < 0 || st.thingIdx >= static_cast<int>(things.size())) continue;
            if (!st.isCreature && !st.moving) continue;
            std::vector<DirectX::XMFLOAT3> pts;
            if (st.moving && !st.waypoints.empty()) {
                pts.reserve(st.waypoints.size());
                for (const auto& wp : st.waypoints) pts.push_back(wp.posDX);
            }
            std::string lbl = "IDLE";
            if (st.hasCreatureAnim) lbl = st.activeCreatureAnim.isCombatAnim ? "COMBAT_ANIM" : "ANIM";
            else if (st.holdingLastFrame) lbl = "HOLD_POSE";
            else if (st.moving) lbl = st.moveKind;
            out.push_back({
                st.alias,
                lbl,
                st.animBankName,
                st.moving ? st.moveSpeed : 0.0f,
                st.scriptQueue.size(),
                things[st.thingIdx].worldPos,
                std::move(pts),
                st.currentWaypointIdx
            });
        }
        return out;
    }

    void Start(
        const CutsceneEntry& entry,
        LandscapeRenderer& renderer,
        TerrainAssets& assets,
        EnvironmentSystem& envSys,
        float& timeOfDay,
        int& envThemeIdx,
        bool startPaused = false)
    {
        Stop(renderer, timeOfDay, envThemeIdx);

        activeEntry_ = entry;
        activeMacroList_ = entry.macro;
        state = startPaused ? EState::Paused : EState::Playing;
        currentMacroIdx = 0;
        currentEditorLine = -1;
        elapsedSec = 0.0f;
        timeCodeFrame_ = -1;
        waitTimer_ = 0.0f;
        waitForCamera_ = false;
        waitForCameraMsg_.clear();
        cameraMessages_.clear();
        waitForDialog_ = false;
        waitTaskActor_.clear();
        waitUnderRadiusActive_ = false;
        waitAnimEventActive_ = false;
        waitingFlagName.clear();
        cameraPauseFlag_ = true;
        animPauseFlag_ = true;      // Retail Fable default: bool AnimationPause = true (dene_scripting_tools.cpp:788)
        scriptFrameProcess_ = true; // Retail Fable default: bool ScriptFrameProcess = true
        fadeInOnSkip_ = true;
        answeredQuestion_ = false;
        extrasProcessed_ = false;
        extrasSaved_.clear();
        registeredActors_.clear();
        letterboxActive = true;
        fadeAlpha = 0.0f;
        fadeStartAlpha = 0.0f;
        fadeTargetAlpha = 0.0f;
        fadeDuration = 0.5f;
        fadeElapsed = 0.0f;
        fadeOutHoldInDuration = 0.5f;
        fadeAutoReturn = false;
        fadeLocked = false;
        fadeColor = { 0.0f, 0.0f, 0.0f };
        activeSubtitle.clear();
        subtitleTimer = 0.0f;
        displaySubtitlesOverFades = false;
        screenTitleText.clear();
        screenTitleTimer = 0.0f;
        debugCameraOverlay = false;
        activeCameraName.clear();
        pendingQuestion = CutscenePendingQuestion{};
        pendingGameInfo = CutscenePendingGameInfo{};
        conversationQueue_.clear();
        conversationActive_ = false;
        shakeTimer = 0.0f;
        shakeTotalDuration = 0.5f;
        shakeStrength = 0.0f;
        activeCamThingIdx_ = -1;
        camStartNode_ = 0;
        camEndNode_ = -1;
        camBaseThingIdx_ = -1;
        camSplineTime_ = 0.0f;
        camSplinePrevTime_ = -1.0f;
        camSplineDuration_ = 0.0f;
        camFovOverride_ = -1.0f;
        camScriptedTargetIdx_ = -1;
        proceduralCamActive_ = false;
        camRotateActive_ = false;
        procCamLerpElapsed_ = 0.0f;
        procCamLerpDuration_ = 0.0f;
        timeFastForwardActive_ = false;
        themeOverrideActive = false;
        themeTransitionTime = 0.0f;
        hasPendingThemeTransition = false;
        activeFadeTask_.active = false;
        activeSlideTask_.active = false;
        activeCamRigTask_.active = false;
        activeCrowdAnimTask_.active = false;
        activeCrowdRippleTask_.active = false;
        activeCrowdKillTask_.active = false;
        dummyParticleLinks_.clear();

        // Snapshot editor camera, colour filter, & time/theme for clean restore on Stop
        savedCamPos = renderer.camPos;
        savedCamYaw = renderer.camYaw;
        savedCamPitch = renderer.camPitch;
        savedCamFov = renderer.camFovDeg;
        savedCamRoll = renderer.camRollRad;
        hasSavedCamera = true;
        savedColourFilter = renderer.screenColourFilter;
        hasSavedColourFilter = true;
        filterAnimating = false;
        savedTimeOfDay = timeOfDay;
        savedEnvThemeIdx = envThemeIdx;

        // Build unified multi-chunk 1m A* navigation grid from loaded region chunks
        navGrid_.BuildFromRenderer(renderer);

        // Snapshot original .tng dirty flags so playing a cutscene never marks map .tng files dirty!
        savedTngDirty_.clear();
        for (const auto& tf : renderer.GetObjects().GetTngFiles()) savedTngDirty_.push_back(tf.dirty);

        // Bind existing scene ScriptNames -> thingIdx
        actorBindings_.clear();
        actorStates_.clear();
        crowds_.clear();
        savedStates_.clear();
        flags_.clear();
        tempSpawnedStartIdx_ = static_cast<int>(renderer.GetObjects().GetTngRecords().size());

        const auto& recs = renderer.GetObjects().GetTngRecords();
        for (int i = 0; i < static_cast<int>(recs.size()); ++i) {
            if (!recs[i].scriptName.empty() && recs[i].scriptName != "NULL") {
                actorBindings_[CutsceneLibrary::ToUpper(recs[i].scriptName)] = i;
            }
        }

        // Auto-spawn a temporary HERO proxy if none exists in the loaded region
        if (actorBindings_.find("HERO") == actorBindings_.end()) {
            DirectX::XMFLOAT3 spawnPos = { renderer.camPos.x, 0.0f, renderer.camPos.z };
            float gh = spawnPos.y;
            if (renderer.SampleTerrainHeight(spawnPos.x, spawnPos.z, gh)) spawnPos.y = gh;
            int heroIdx = SpawnTempActor(renderer, assets, "CREATURE_HERO", spawnPos, "HERO");
            if (heroIdx >= 0) {
                actorBindings_["HERO"] = heroIdx;
            }
        }

        // Retail Fable (dene_scripting_tools.cpp:805): check if Macro[0] is "FadeOut 0.5,0"
        // SetupCond is ALWAYS executed before Macro
        for (const auto& sc : activeEntry_.setupCond) {
            ExecuteCommand(sc, renderer, assets, envSys, timeOfDay, envThemeIdx, true);
        }
        UpdateActors(0.0f, renderer, assets);
        statusMessage = (startPaused ? "Paused: " : "Playing: ") + activeEntry_.name;
    }

    void Stop(LandscapeRenderer& renderer, float& timeOfDay, int& envThemeIdx) {
        if (state == EState::Stopped && savedStates_.empty() && tempSpawnedStartIdx_ < 0) return;

        auto& objs = renderer.GetObjects();
        auto& recs = objs.GetTngRecords();

        // 1. Remove any temporary actors/props/lights spawned during cutscene
        if (tempSpawnedStartIdx_ >= 0 && tempSpawnedStartIdx_ < static_cast<int>(recs.size())) {
            while (static_cast<int>(recs.size()) > tempSpawnedStartIdx_) {
                objs.DeleteThing(static_cast<int>(recs.size()) - 1);
            }
        }
        tempSpawnedStartIdx_ = -1;

        // 2. Restore original transforms, defTypes, and appearance morph seeds of modified Things
        for (const auto& kv : savedStates_) {
            int idx = kv.first;
            if (idx >= 0 && idx < static_cast<int>(recs.size())) {
                recs[idx].posFable = kv.second.posFable;
                recs[idx].fwdFable = kv.second.fwdFable;
                recs[idx].upFable = kv.second.upFable;
                recs[idx].defType = kv.second.defType;
                if (kv.second.hadAppearanceMorph) {
                    recs[idx].GetOrAddCtc("CTCRandomAppearanceMorph").SetProp("Seed", kv.second.appearanceSeedVal);
                }
                else {
                    recs[idx].RemoveCtc("CTCRandomAppearanceMorph");
                }
                objs.SyncThingFromRecord(idx);
            }
        }

        // Restore original .tng dirty flags
        auto& tngFiles = objs.GetTngFiles();
        for (size_t fi = 0; fi < savedTngDirty_.size() && fi < tngFiles.size(); ++fi) {
            tngFiles[fi].dirty = savedTngDirty_[fi];
        }
        savedTngDirty_.clear();
        savedStates_.clear();
        objs.ClearHiddenThings();
        objs.ClearThingAlphas();
        objs.ClearThingLightOverrides();
        objs.ReleaseAnimOverrideVBs();

        // 3. Clear any runtime cutscene particle effects
        renderer.GetParticles().ClearRuntimeEffects();
        dummyParticleLinks_.clear();

        // 4. Restore camera, screen colour filter, time of day, and environment theme
        if (hasSavedCamera) {
            renderer.camPos = savedCamPos;
            renderer.camYaw = savedCamYaw;
            renderer.camPitch = savedCamPitch;
            renderer.camFovDeg = savedCamFov;
            renderer.camRollRad = savedCamRoll;
            hasSavedCamera = false;
        }
        if (hasSavedColourFilter) {
            renderer.screenColourFilter = savedColourFilter;
            hasSavedColourFilter = false;
        }
        filterAnimating = false;
        timeFastForwardActive_ = false;
        themeOverrideActive = false;
        themeTransitionTime = 0.0f;
        hasPendingThemeTransition = true; // snap editor environment back immediately on Stop
        timeOfDay = savedTimeOfDay;
        envThemeIdx = savedEnvThemeIdx;

        actorBindings_.clear();
        actorStates_.clear();
        crowds_.clear();
        flags_.clear();
        registeredActors_.clear();
        extrasSaved_.clear();
        conversationQueue_.clear();
        conversationActive_ = false;
        activeMacroList_.clear();
        state = EState::Stopped;
        currentMacroIdx = 0;
        currentEditorLine = -1;
        letterboxActive = false;
        fadeAlpha = 0.0f;
        fadeLocked = false;
        fadeAutoReturn = false;
        activeSubtitle.clear();
        subtitleTimer = 0.0f;
        screenTitleText.clear();
        screenTitleTimer = 0.0f;
        pendingQuestion = CutscenePendingQuestion{};
        pendingGameInfo = CutscenePendingGameInfo{};
        waitingFlagName.clear();
        activeCamThingIdx_ = -1;
        proceduralCamActive_ = false;
        camRotateActive_ = false;
        activeFadeTask_.active = false;
        activeSlideTask_.active = false;
        activeCamRigTask_.active = false;
        activeCrowdAnimTask_.active = false;
        activeCrowdRippleTask_.active = false;
        activeCrowdKillTask_.active = false;
        statusMessage = "Stopped.";
    }

    void StepOneCommand(
        LandscapeRenderer& renderer,
        TerrainAssets& assets,
        EnvironmentSystem& envSys,
        float& timeOfDay,
        int& envThemeIdx)
    {
        if (state == EState::Stopped) return;
        waitTimer_ = 0.0f;
        waitForCamera_ = false;
        waitForCameraMsg_.clear();
        waitForDialog_ = false;
        waitTaskActor_.clear();
        waitUnderRadiusActive_ = false;
        waitAnimEventActive_ = false;
        waitingFlagName.clear();
        activeFadeTask_.active = false;
        activeSlideTask_.active = false;
        activeCamRigTask_.active = false;
        activeCrowdAnimTask_.active = false;
        activeCrowdRippleTask_.active = false;
        activeCrowdKillTask_.active = false;
        if (currentMacroIdx < static_cast<int>(activeMacroList_.size())) {
            const auto& cmd = activeMacroList_[currentMacroIdx++];
            currentEditorLine = cmd.editorLineIdx;
            lastExecutedCmd = cmd.rawText;
            ExecuteCommand(cmd, renderer, assets, envSys, timeOfDay, envThemeIdx, false);
            UpdateActors(0.0f, renderer, assets);
            UpdateCamera(0.0f, renderer);
        }
    }

    // Rewinds cleanly by re-simulating from start up to (currentMacroIdx - 1)
    void StepPreviousCommand(
        LandscapeRenderer& renderer,
        TerrainAssets& assets,
        EnvironmentSystem& envSys,
        float& timeOfDay,
        int& envThemeIdx)
    {
        if (state == EState::Stopped) return;
        int targetCount = (std::max)(0, currentMacroIdx - 1);
        CutsceneEntry entryCopy = activeEntry_;
        bool wasPlaying = (state == EState::Playing);
        Start(entryCopy, renderer, assets, envSys, timeOfDay, envThemeIdx, true);
        for (int i = 0; i < targetCount && i < static_cast<int>(activeMacroList_.size()); ++i) {
            const auto& cmd = activeMacroList_[currentMacroIdx++];
            currentEditorLine = cmd.editorLineIdx;
            lastExecutedCmd = cmd.rawText;
            ExecuteCommand(cmd, renderer, assets, envSys, timeOfDay, envThemeIdx, true);
            if (fadeDuration > 0.001f) fadeAlpha = fadeTargetAlpha;
        }
        waitTimer_ = 0.0f;
        waitForCamera_ = false;
        waitForCameraMsg_.clear();
        waitForDialog_ = false;
        waitTaskActor_.clear();
        waitUnderRadiusActive_ = false;
        waitAnimEventActive_ = false;
        waitingFlagName.clear();
        UpdateActors(0.0f, renderer, assets);
        UpdateCamera(0.0f, renderer);
        state = wasPlaying ? EState::Playing : EState::Paused;
    }

    void Skip(
        LandscapeRenderer& renderer,
        TerrainAssets& assets,
        EnvironmentSystem& envSys,
        float& timeOfDay,
        int& envThemeIdx)
    {
        if (state == EState::Stopped) return;
        pendingQuestion.active = false;
        pendingGameInfo.active = false;
        conversationQueue_.clear();
        conversationActive_ = false;
        activeSubtitle.clear();
        subtitleTimer = 0.0f;
        for (const auto& sc : activeEntry_.skipCond) {
            ExecuteCommand(sc, renderer, assets, envSys, timeOfDay, envThemeIdx, true);
        }
        UpdateActors(0.0f, renderer, assets);
        if (fadeInOnSkip_) {
            fadeLocked = false;
            fadeAutoReturn = false;
            fadeStartAlpha = fadeAlpha;
            fadeTargetAlpha = 0.0f;
            fadeDuration = (std::max)(0.05f, fadeOutHoldInDuration);
            fadeElapsed = 0.0f;
        }
        currentMacroIdx = static_cast<int>(activeMacroList_.size());
        state = EState::Paused;
        statusMessage = "Skipped (SkipCond executed).";
    }

    void Update(
        float rawDt,
        LandscapeRenderer& renderer,
        TerrainAssets& assets,
        EnvironmentSystem& envSys,
        float& timeOfDay,
        int& envThemeIdx)
    {
        if (state == EState::Stopped) return;
        float dt = (state == EState::Playing && !IsWaitingForUserPrompt())
            ? (rawDt * std::clamp(playbackSpeed, 0.1f, 4.0f))
            : 0.0f;
        elapsedSec += dt;
        if (timeCodeFrame_ >= 0 && dt > 0.0f) {
            timeCodeAccum_ += dt * 15.0f;
            int inc = static_cast<int>(std::floor(timeCodeAccum_));
            if (inc > 0) {
                timeCodeFrame_ += inc;
                timeCodeAccum_ -= static_cast<float>(inc);
            }
        }

        // 1. Update Screen Fade (including auto-return colored fades like white/red/fire)
        if (fadeDuration > 0.001f && fadeElapsed < fadeDuration) {
            fadeElapsed = (std::min)(fadeDuration, fadeElapsed + dt);
            float t = fadeElapsed / fadeDuration;
            fadeAlpha = fadeStartAlpha + (fadeTargetAlpha - fadeStartAlpha) * t;
            if (fadeElapsed >= fadeDuration && fadeAutoReturn && fadeTargetAlpha >= 0.99f && !fadeLocked) {
                fadeAutoReturn = false;
                fadeStartAlpha = fadeAlpha;
                fadeTargetAlpha = 0.0f;
                fadeDuration = (std::max)(0.05f, fadeOutHoldInDuration);
                fadeElapsed = 0.0f;
            }
        }

        // 2. Update Real DX11 Screen Colour Filter (TintScreenTo / TintScreenOut)
        if (filterAnimating && dt > 0.0f) {
            filterElapsed = (std::min)(filterDuration, filterElapsed + dt);
            float t = (filterDuration > 1e-4f) ? std::clamp(filterElapsed / filterDuration, 0.0f, 1.0f) : 1.0f;
            auto lerpF = [t](float a, float b) { return a + (b - a) * t; };
            auto& cf = renderer.screenColourFilter;
            cf.alpha      = lerpF(filterStart.alpha,      filterTarget.alpha);
            cf.saturation = lerpF(filterStart.saturation, filterTarget.saturation);
            cf.contrast   = lerpF(filterStart.contrast,   filterTarget.contrast);
            cf.brightness = lerpF(filterStart.brightness, filterTarget.brightness);
            cf.tint[0]    = lerpF(filterStart.tint[0],    filterTarget.tint[0]);
            cf.tint[1]    = lerpF(filterStart.tint[1],    filterTarget.tint[1]);
            cf.tint[2]    = lerpF(filterStart.tint[2],    filterTarget.tint[2]);
            if (t >= 1.0f) filterAnimating = false;
        }

        // 3. Update FastForwardTimeTo smooth time-of-day transition
        if (timeFastForwardActive_ && dt > 0.0f) {
            timeFFElapsed_ = (std::min)(timeFFDuration_, timeFFElapsed_ + dt);
            float t = (timeFFDuration_ > 1e-4f) ? std::clamp(timeFFElapsed_ / timeFFDuration_, 0.0f, 1.0f) : 1.0f;
            float curH = timeFFStart_ + timeFFDelta_ * t;
            timeOfDay = std::fmod(curH + 240.0f, 24.0f);
            if (t >= 1.0f) timeFastForwardActive_ = false;
        }

        // 4. Update Screen Title & Subtitles / Conversation Queue
        if (screenTitleTimer > 0.0f && dt > 0.0f) {
            screenTitleTimer = (std::max)(0.0f, screenTitleTimer - dt);
            if (screenTitleTimer <= 0.0f) screenTitleText.clear();
        }
        if (subtitleTimer > 0.0f && dt > 0.0f) {
            subtitleTimer = (std::max)(0.0f, subtitleTimer - dt);
            if (subtitleTimer <= 0.0f) {
                activeSubtitle.clear();
                if (!conversationQueue_.empty()) {
                    PlayNextConversationLine(renderer, assets.GetGameRoot());
                }
                else {
                    conversationActive_ = false;
                    waitForDialog_ = false;
                }
            }
        }
        else if (subtitleTimer <= 0.0f && !conversationQueue_.empty() && dt > 0.0f) {
            PlayNextConversationLine(renderer, assets.GetGameRoot());
        }

        // 5. Update Actors (A* movement, avoidance, facing, skeletal anims, held props, attached particles)
        UpdateActors(dt, renderer, assets);

        // 6. Update Cutscene Camera (spline + events, procedural, orbit, shake)
        UpdateCamera(dt, renderer);

        if (state != EState::Playing || IsWaitingForUserPrompt()) return;

        // 7. Update Blocking Multi-Frame Tasks (entity fades, slides, camera rig, staggered crowd ops)
        if (UpdateBlockingTasks(dt, renderer, assets)) return;

        // 8. Check Blocking Wait Conditions
        if (waitTimer_ > 0.0f) {
            waitTimer_ = (std::max)(0.0f, waitTimer_ - dt);
            if (waitTimer_ > 0.0f) return;
        }
        if (waitForDialog_) {
            if (subtitleTimer > 0.0f || !conversationQueue_.empty()) return;
            waitForDialog_ = false;
        }
        if (!waitForCameraMsg_.empty()) {
            auto mit = std::find(cameraMessages_.begin(), cameraMessages_.end(), waitForCameraMsg_);
            if (mit != cameraMessages_.end()) {
                cameraMessages_.erase(mit);
                waitForCameraMsg_.clear();
            }
            else {
                // Safety: if the spline camera finished without emitting this message, unblock cleanly
                bool camStillRunning = (activeCamThingIdx_ >= 0 && camSplineDuration_ > 0.01f && camSplineTime_ < camSplineDuration_ + 0.05f);
                if (camStillRunning) return;
                waitForCameraMsg_.clear();
            }
        }
        if (waitForCamera_) {
            bool splineRunning = (activeCamThingIdx_ >= 0 && camSplineDuration_ > 0.01f && camSplineTime_ < camSplineDuration_);
            bool procRunning = (proceduralCamActive_ && procCamLerpDuration_ > 0.001f && procCamLerpElapsed_ < procCamLerpDuration_);
            bool rotRunning = (camRotateActive_ && camRotateDuration_ > 0.001f && camRotateElapsed_ < camRotateDuration_);
            if (splineRunning || procRunning || rotRunning) return;
            waitForCamera_ = false;
        }
        if (waitUnderRadiusActive_) {
            DirectX::XMFLOAT3 pA, pB;
            bool ok = GetThingWorldPos(waitUnderActorIdx_, renderer, pA) && GetThingWorldPos(waitUnderTargetIdx_, renderer, pB);
            if (ok) {
                float dx = pA.x - pB.x, dy = pA.y - pB.y, dz = pA.z - pB.z;
                if (dx * dx + dy * dy + dz * dz < waitUnderRadius_ * waitUnderRadius_) {
                    waitUnderRadiusActive_ = false;
                }
                else {
                    // Safety check: if actor isn't moving anymore and target isn't moving, don't hang forever
                    waitUnderTimeout_ -= dt;
                    if (waitUnderTimeout_ > 0.0f) return;
                    waitUnderRadiusActive_ = false;
                }
            }
            else {
                waitUnderRadiusActive_ = false;
            }
        }
        if (waitAnimEventActive_) {
            auto it = actorStates_.find(waitAnimEventActor_);
            if (it != actorStates_.end() && it->second.animActive && it->second.animDuration > 1e-4f) {
                float norm = it->second.animTime / it->second.animDuration;
                if (norm < waitAnimEventNormTime_) return;
            }
            waitAnimEventActive_ = false;
        }
        if (!waitingFlagName.empty()) {
            auto fit = flags_.find(waitingFlagName);
            bool curVal = (fit != flags_.end()) ? fit->second : false;
            if (curVal != waitingFlagExpected) return;
            waitingFlagName.clear();
        }
        if (!waitTaskActor_.empty()) {
            auto it = actorStates_.find(waitTaskActor_);
            if (it != actorStates_.end() && it->second.IsPerformingScriptTask()) {
                return;
            }
            waitTaskActor_.clear();
        }

        // 9. Execute Macro Commands until a blocking command or end of active macro list
        int safetyBurst = 64;
        while (currentMacroIdx < static_cast<int>(activeMacroList_.size()) && safetyBurst-- > 0) {
            const auto& cmd = activeMacroList_[currentMacroIdx++];
            currentEditorLine = cmd.editorLineIdx;
            lastExecutedCmd = cmd.rawText;
            bool blocked = ExecuteCommand(cmd, renderer, assets, envSys, timeOfDay, envThemeIdx, false);
            if (blocked) break;
        }

        if (currentMacroIdx >= static_cast<int>(activeMacroList_.size()) &&
            waitTimer_ <= 0.0f && !waitForDialog_ && !waitForCamera_ && waitForCameraMsg_.empty() &&
            waitTaskActor_.empty() && !waitUnderRadiusActive_ && !waitAnimEventActive_ &&
            waitingFlagName.empty() && !IsWaitingForUserPrompt() &&
            !activeFadeTask_.active && !activeSlideTask_.active && !activeCamRigTask_.active &&
            !activeCrowdAnimTask_.active && !activeCrowdRippleTask_.active && !activeCrowdKillTask_.active)
        {
            state = EState::Paused;
            statusMessage = "Cutscene finished.";
        }
    }

    int GetTotalMacroCount() const { return static_cast<int>(activeMacroList_.size()); }

private:
    struct EntityFadeTask {
        bool active = false;
        int thing1Idx = -1;
        int thing2Idx = -1;
        bool crossFade = false; // true: thing1 1->0, thing2 0->1; false: both startAlpha->endAlpha
        float startAlpha = 1.0f;
        float endAlpha = 0.0f;
        float elapsed = 0.0f;
        float duration = 0.5f;
    };

    struct SlideBlockingTask {
        bool active = false;
        int thingIdx = -1;
        DirectX::XMFLOAT3 startPos = {};
        DirectX::XMFLOAT3 endPos = {};
        float startYaw = 0.0f;
        float yawDelta = 0.0f;
        bool rotate = true;
        float elapsed = 0.0f;
        float duration = 1.0f;
    };

    struct CameraRigTask {
        bool active = false;
        int camIdx = -1;
        int rigTargetIdx = -1;
        DirectX::XMFLOAT3 offsetDX = {};
        float elapsed = 0.0f;
        float duration = 1.0f;
    };

    struct CrowdAnimateTask {
        bool active = false;
        bool combat = false;
        std::vector<std::string> members;
        std::string animName;
        float duration = 1.0f;
        float elapsed = 0.0f;
        float interval = 0.2f;
        float nextTriggerTime = 0.0f;
        float randomRange = 0.0f;
        bool sequential = false;
        int seqCursor = 0;
        bool loop = false;
        int loopCount = -1;
        bool overwrite = false;
        bool queue = false;
    };

    struct CrowdRippleTask {
        bool active = false;
        std::vector<std::string> members;
        std::string markerPrefix;
        float preDelay = 0.0f;
        float duration = 1.0f;
        float elapsed = 0.0f;
        int nextMarkerIdx = 0;
        int nextMemberIdx = 0;
        float stepCooldown = 0.0f;
    };

    struct CrowdKillTask {
        bool active = false;
        std::vector<int> thingIndices;
        size_t cursor = 0;
        float elapsed = 0.0f;
        float duration = 1.0f;
        float stepInterval = 0.066667f;
        float accum = 0.0f;
    };

    struct SavedExtraEntry {
        int thingIdx = -1;
        DirectX::XMFLOAT3 posDX = {};
        DirectX::XMFLOAT3 fwdFable = {};
    };

    CutsceneEntry activeEntry_;
    std::vector<CutsceneCommand> activeMacroList_;
    CutsceneNavGrid navGrid_;
    std::unordered_map<std::string, int> actorBindings_;
    std::unordered_map<std::string, CutsceneActorState> actorStates_;
    std::unordered_map<std::string, std::vector<std::string>> crowds_;
    std::unordered_map<int, SavedThingState> savedStates_;
    std::vector<bool> savedTngDirty_;
    std::unordered_set<std::string> registeredActors_;
    std::vector<SavedExtraEntry> extrasSaved_;
    bool extrasProcessed_ = false;
    WorldAnimPlayer animBank_;
    CutsceneTextBank textBank_;
    CutsceneAnimEventBank animEventBank_;
    std::unordered_map<std::string, bool> flags_;
    std::vector<CutsceneDummyParticleLink> dummyParticleLinks_;
    int tempSpawnedStartIdx_ = -1;

    // Conversation queue (DialogSpeak / InteractiveSpeak / InteractiveSpeakGroup / WaitActiveDialog)
    std::deque<CutsceneConversationLine> conversationQueue_;
    bool conversationActive_ = false;

    // Logical timing & waits
    int timeCodeFrame_ = -1;
    float timeCodeAccum_ = 0.0f;
    float waitTimer_ = 0.0f;
    bool waitForCamera_ = false;
    std::string waitForCameraMsg_;
    std::vector<std::string> cameraMessages_;
    bool waitForDialog_ = false;
    std::string waitTaskActor_;
    bool waitUnderRadiusActive_ = false;
    int waitUnderActorIdx_ = -1;
    int waitUnderTargetIdx_ = -1;
    float waitUnderRadius_ = 1.0f;
    float waitUnderTimeout_ = 15.0f;
    bool waitAnimEventActive_ = false;
    std::string waitAnimEventActor_;
    float waitAnimEventNormTime_ = 0.5f;

    bool cameraPauseFlag_ = true;
    bool animPauseFlag_ = true;
    bool scriptFrameProcess_ = true;
    bool fadeInOnSkip_ = true;
    bool answeredQuestion_ = false;

    // FastForwardTimeTo
    bool timeFastForwardActive_ = false;
    float timeFFStart_ = 12.0f;
    float timeFFDelta_ = 0.0f;
    float timeFFElapsed_ = 0.0f;
    float timeFFDuration_ = 1.0f;

    // Blocking coroutine tasks
    EntityFadeTask activeFadeTask_;
    SlideBlockingTask activeSlideTask_;
    CameraRigTask activeCamRigTask_;
    CrowdAnimateTask activeCrowdAnimTask_;
    CrowdRippleTask activeCrowdRippleTask_;
    CrowdKillTask activeCrowdKillTask_;

    // Active Spline/Scripted Camera
    int activeCamThingIdx_ = -1;
    int camStartNode_ = 0;
    int camEndNode_ = -1;
    int camBaseThingIdx_ = -1;
    int camScriptedTargetIdx_ = -1;
    float camSplineTime_ = 0.0f;
    float camSplinePrevTime_ = -1.0f;
    float camSplineDuration_ = 0.0f;
    float camFovOverride_ = -1.0f;

    // Procedural Camera (LookAt / LookBetween / FOVLookBetween / Path)
    bool proceduralCamActive_ = false;
    DirectX::XMFLOAT3 procCamStartPos_ = {};
    DirectX::XMFLOAT3 procCamEndPos_ = {};
    DirectX::XMFLOAT3 procCamStartTarget_ = {};
    DirectX::XMFLOAT3 procCamEndTarget_ = {};
    int procCamTargetThingIdx_ = -1;
    float procCamLerpElapsed_ = 0.0f;
    float procCamLerpDuration_ = 0.0f;
    float procCamFov_ = 45.0f;

    // CameraRotateThing (CScriptModuleDollyThing)
    bool camRotateActive_ = false;
    int camRotateTargetIdx_ = -1;
    DirectX::XMFLOAT3 camRotateOffsetDX_ = {};
    float camRotateElapsed_ = 0.0f;
    float camRotateDuration_ = 2.0f;

    static bool IsTrueArg(const std::string& s) {
        std::string u = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(s));
        return u == "TRUE" || u == "1" || u == "YES";
    }
    static bool IsFalseArg(const std::string& s) {
        std::string u = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(s));
        return u == "FALSE" || u == "0" || u == "NO";
    }
    static bool IsNullArg(const std::string& s) {
        std::string u = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(s));
        return u.empty() || u == "NULL";
    }
    static float WrapAnglePi(float a) {
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float kTwoPi = 6.28318530717958647692f;
        while (a > kPi) a -= kTwoPi;
        while (a < -kPi) a += kTwoPi;
        return a;
    }

    int FindThingByName(const std::string& name, LandscapeRenderer& renderer) {
        std::string u = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(name));
        if (u.empty() || u == "NULL") return -1;
        auto it = actorBindings_.find(u);
        if (it != actorBindings_.end()) return it->second;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        for (int i = 0; i < static_cast<int>(recs.size()); ++i) {
            if (CutsceneLibrary::ToUpper(recs[i].scriptName) == u) {
                actorBindings_[u] = i;
                return i;
            }
        }
        return -1;
    }

    int FindThingByUID(uint64_t uid, const LandscapeRenderer& renderer) const {
        if (uid == 0) return -1;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        for (int i = 0; i < static_cast<int>(recs.size()); ++i) {
            if (recs[i].uid == uid) return i;
        }
        return -1;
    }

    void FindAllThingsByScriptName(const std::string& name, LandscapeRenderer& renderer, std::vector<int>& out) {
        std::string u = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(name));
        if (u.empty() || u == "NULL") return;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        for (int i = 0; i < static_cast<int>(recs.size()); ++i) {
            if (CutsceneLibrary::ToUpper(recs[i].scriptName) == u) out.push_back(i);
        }
    }

    void SaveStateIfNeeded(int thingIdx, LandscapeRenderer& renderer) {
        if (thingIdx < 0 || savedStates_.count(thingIdx)) return;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        if (thingIdx < static_cast<int>(recs.size())) {
            SavedThingState sv;
            sv.posFable = recs[thingIdx].posFable;
            sv.fwdFable = recs[thingIdx].fwdFable;
            sv.upFable = recs[thingIdx].upFable;
            sv.defType = recs[thingIdx].defType;
            if (const auto* morph = recs[thingIdx].FindCtc("CTCRandomAppearanceMorph")) {
                sv.hadAppearanceMorph = true;
                sv.appearanceSeedVal = morph->GetProp("Seed", "0");
            }
            savedStates_[thingIdx] = std::move(sv);
        }
    }

    bool GetThingWorldPos(int thingIdx, const LandscapeRenderer& renderer, DirectX::XMFLOAT3& outPos) const {
        const auto& things = renderer.GetObjects().GetThings();
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things.size())) return false;
        outPos = things[thingIdx].worldPos;
        return true;
    }

    bool GetThingFocalPos(int thingIdx, const LandscapeRenderer& renderer, DirectX::XMFLOAT3& outPos) const {
        const auto& things = renderer.GetObjects().GetThings();
        if (thingIdx < 0 || thingIdx >= static_cast<int>(things.size())) return false;
        outPos = things[thingIdx].worldPos;
        if (things[thingIdx].isCreature) {
            outPos.y += 1.45f;
        }
        else if (!things[thingIdx].isMarker) {
            outPos.y += things[thingIdx].pickCenterOffsetY;
        }
        return true;
    }

    bool GetThingForwardDX(int thingIdx, const LandscapeRenderer& renderer, DirectX::XMFLOAT3& outFwd) const {
        const auto& recs = renderer.GetObjects().GetTngRecords();
        if (thingIdx < 0 || thingIdx >= static_cast<int>(recs.size())) return false;
        DirectX::XMFLOAT3 f = recs[thingIdx].fwdFable;
        float len = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
        if (len < 1e-4f) { outFwd = { 0.0f, 0.0f, 1.0f }; return true; }
        outFwd = { f.x / len, f.z / len, f.y / len };
        return true;
    }

    float GetThingYawRad(int thingIdx, const LandscapeRenderer& renderer) const {
        const auto& recs = renderer.GetObjects().GetTngRecords();
        if (thingIdx < 0 || thingIdx >= static_cast<int>(recs.size())) return 0.0f;
        return std::atan2(recs[thingIdx].fwdFable.x, recs[thingIdx].fwdFable.y);
    }

    void CopyThingOrientation(int dstIdx, int srcIdx, LandscapeRenderer& renderer) {
        auto& objs = renderer.GetObjects();
        auto& recs = objs.GetTngRecords();
        if (dstIdx < 0 || dstIdx >= static_cast<int>(recs.size())) return;
        if (srcIdx < 0 || srcIdx >= static_cast<int>(recs.size())) return;
        SaveStateIfNeeded(dstIdx, renderer);
        DirectX::XMFLOAT3 fwd = recs[srcIdx].fwdFable;
        DirectX::XMFLOAT3 up  = recs[srcIdx].upFable;
        objs.UpdateThingTransformFast(dstIdx, nullptr, &fwd, &up);
    }

    void SetThingWorldPos(int thingIdx, LandscapeRenderer& renderer, const DirectX::XMFLOAT3& wp) {
        auto& objs = renderer.GetObjects();
        auto& recs = objs.GetTngRecords();
        if (thingIdx < 0 || thingIdx >= static_cast<int>(recs.size())) return;
        SaveStateIfNeeded(thingIdx, renderer);
        objs.UpdateThingTransformFast(thingIdx, &wp, nullptr, nullptr);
    }

    void SetThingYaw(int thingIdx, LandscapeRenderer& renderer, float yawRad) {
        auto& objs = renderer.GetObjects();
        auto& recs = objs.GetTngRecords();
        if (thingIdx < 0 || thingIdx >= static_cast<int>(recs.size())) return;
        SaveStateIfNeeded(thingIdx, renderer);
        DirectX::XMFLOAT3 fwd = { std::sin(yawRad), std::cos(yawRad), 0.0f };
        objs.UpdateThingTransformFast(thingIdx, nullptr, &fwd, nullptr);
    }

    void SetThingPosAndYaw(int thingIdx, LandscapeRenderer& renderer, const DirectX::XMFLOAT3& wp, float yawRad) {
        auto& objs = renderer.GetObjects();
        auto& recs = objs.GetTngRecords();
        if (thingIdx < 0 || thingIdx >= static_cast<int>(recs.size())) return;
        SaveStateIfNeeded(thingIdx, renderer);
        DirectX::XMFLOAT3 fwd = { std::sin(yawRad), std::cos(yawRad), 0.0f };
        objs.UpdateThingTransformFast(thingIdx, &wp, &fwd, nullptr);
    }

    void FaceThingTowards(int actorIdx, int targetIdx, LandscapeRenderer& renderer, bool immediate = true, CutsceneActorState* optSt = nullptr) {
        DirectX::XMFLOAT3 pA, pB;
        if (GetThingWorldPos(actorIdx, renderer, pA) && GetThingWorldPos(targetIdx, renderer, pB)) {
            float dx = pB.x - pA.x;
            float dz = pB.z - pA.z;
            if (dx * dx + dz * dz > 1e-4f) {
                float targetYaw = std::atan2(dx, dz);
                if (immediate || !optSt) {
                    SetThingYaw(actorIdx, renderer, targetYaw);
                    if (optSt) optSt->smoothTurnActive = false;
                }
                else {
                    optSt->smoothTurnActive = true;
                    optSt->targetYawRad = targetYaw;
                }
            }
        }
    }

    // Computes exact retail Fable movement speed (m/s) from an animation's MovementVector and Duration
    // (matches NCreatureMode::GetMovementSpeedFromAnimation in creature_mode_stand_base.cpp:260-272
    // and CThingCreatureBase::InitialiseMovementSpeed in thing_creature_base.cpp:826-840).
    // Uses graphics.big entry subHeader directly in memory (zero disk I/O).
    float ComputeAnimSpeedMps(
        int thingIdx,
        const std::string& logicalName,
        const std::string& preferredGroup,
        const LandscapeRenderer& renderer,
        const TerrainAssets& assets,
        float* outCycleMetres = nullptr)
    {
        if (outCycleMetres) *outCycleMetres = 0.0f;
        std::string resolvedName;
        int eIdx = ResolveAnimBankIndex(thingIdx, logicalName, renderer, assets, resolvedName, preferredGroup);
        if (eIdx < 0 || eIdx >= static_cast<int>(animBank_.entries.size())) return 0.0f;
        const auto& entry = animBank_.entries[static_cast<size_t>(eIdx)];
        if (entry.subHeader.size() < 24) return 0.0f;

        C3DAnimationInfo hdr;
        if (!hdr.Deserialize(entry.subHeader)) return 0.0f;
        float distCm = std::sqrt(
            hdr.MovementVector.x * hdr.MovementVector.x +
            hdr.MovementVector.y * hdr.MovementVector.y +
            hdr.MovementVector.z * hdr.MovementVector.z);
        if (distCm <= 1e-4f || hdr.Duration <= 1e-4f) return 0.0f;

        float scale = 1.0f;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        if (thingIdx >= 0 && thingIdx < static_cast<int>(recs.size())) {
            if (const auto* def = assets.objectDefs.Find(recs[thingIdx].defType)) {
                if (def->hasRenderSizeX && def->renderSizeX > 0.05f) scale *= def->renderSizeX;
            }
        }
        float metres = distCm * 0.01f * scale;
        if (outCycleMetres) *outCycleMetres = metres;
        return metres / hdr.Duration;
    }

    void RefreshActorDefaultSpeeds(CutsceneActorState& st, int thingIdx, const LandscapeRenderer& renderer, const TerrainAssets& assets) {
        // Compute natural animation-driven speeds from ST_WALK / ST_JOG / ST_RUN (group "STAND" -> ungrouped)
        float animWalk = ComputeAnimSpeedMps(thingIdx, "ST_WALK", "STAND", renderer, assets);
        float animJog  = ComputeAnimSpeedMps(thingIdx, "ST_JOG",  "STAND", renderer, assets);
        float animRun  = ComputeAnimSpeedMps(thingIdx, "ST_RUN",  "STAND", renderer, assets);

        float defWalk = 0.0f, defJog = 0.0f, defRun = 0.0f;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        if (thingIdx >= 0 && thingIdx < static_cast<int>(recs.size())) {
            if (const auto* def = assets.objectDefs.Find(recs[thingIdx].defType)) {
                // Fable creature def speeds are meters per 15Hz frame (* 15.0f = m/s).
                // When 0 (standard for Hero & most NPCs), Fable derives speed from the animation's MovementVector.
                if (def->hasMaxWalkingSpeed && def->maxWalkingSpeed > 1e-4f) defWalk = def->maxWalkingSpeed * 15.0f;
                if (def->hasMaxJoggingSpeed && def->maxJoggingSpeed > 1e-4f) defJog  = def->maxJoggingSpeed * 15.0f;
                if (def->hasMaxRunningSpeed && def->maxRunningSpeed > 1e-4f) defRun  = def->maxRunningSpeed * 15.0f;
                if (def->hasNavRadius)   st.navRadius   = def->navRadius;
                if (def->hasMinPathCost) st.minPathCost = def->minPathCost;
                if (def->hasMaxPathCost) st.maxPathCost = def->maxPathCost;
            }
        }

        st.defaultWalkSpeed = (defWalk > 1e-3f) ? defWalk : ((animWalk > 1e-3f) ? animWalk : 1.6f);
        st.defaultJogSpeed  = (defJog  > 1e-3f) ? defJog  : ((animJog  > 1e-3f) ? animJog  : (st.defaultWalkSpeed * 1.9f));
        st.defaultRunSpeed  = (defRun  > 1e-3f) ? defRun  : ((animRun  > 1e-3f) ? animRun  : (st.defaultWalkSpeed * 2.8f));
        st.walkSpeed = st.defaultWalkSpeed;
        st.runSpeed  = st.defaultRunSpeed;
    }

    // Initializes or fetches actor state with retail creature default speeds (def or animation MovementVector)
    CutsceneActorState& GetOrInitActorState(const std::string& actorKey, int thingIdx, const LandscapeRenderer& renderer, const TerrainAssets& assets) {
        auto it = actorStates_.find(actorKey);
        if (it != actorStates_.end() && it->second.thingIdx == thingIdx) {
            return it->second;
        }
        auto& st = actorStates_[actorKey];
        st = CutsceneActorState{};
        st.thingIdx = thingIdx;
        st.alias = actorKey;
        const auto& things = renderer.GetObjects().GetThings();
        st.isCreature = (thingIdx >= 0 && thingIdx < static_cast<int>(things.size())) ? things[thingIdx].isCreature : true;
        RefreshActorDefaultSpeeds(st, thingIdx, renderer, assets);
        return st;
    }

    int SpawnTempActor(LandscapeRenderer& renderer, TerrainAssets& assets, const std::string& defName, const DirectX::XMFLOAT3& wp, const std::string& scriptName, const DirectX::XMFLOAT3* optFwdFable = nullptr) {
        auto& objs = renderer.GetObjects();
        if (objs.GetTngFiles().empty()) return -1;
        int mapIdx = objs.FindMapIndexForWorldPos(wp.x, wp.z);
        if (mapIdx < 0) mapIdx = 0;
        const auto& fm = objs.GetTngFiles()[mapIdx];
        float sx = (std::fabs(fm.stepX) > 1e-5f) ? fm.stepX : 1.0f;
        float sz = (std::fabs(fm.stepZ) > 1e-5f) ? fm.stepZ : 1.0f;

        TngThingRecord rec;
        rec.mapIndex = mapIdx;
        rec.sectionName = "NULL";
        const ObjectGraphicDef* def = assets.objectDefs.Find(defName);
        rec.category = (def && def->isCreature) ? "AICreature" : "Object";
        rec.player = (rec.category == "AICreature") ? 4 : -1;
        rec.uid = objs.GenerateUniqueThingUID();
        rec.defType = defName;
        rec.scriptName = scriptName.empty() ? "NULL" : scriptName;
        rec.scriptData = "\"NULL\"";
        rec.posFable = { (wp.x - fm.baseX) / sx, (wp.z - fm.baseZ) / sz, wp.y };
        rec.fwdFable = optFwdFable ? *optFwdFable : DirectX::XMFLOAT3{ 0.0f, 1.0f, 0.0f };
        rec.upFable = { 0.0f, 0.0f, 1.0f };
        rec.hasHealth = true;
        rec.health = 100.0f;
        return objs.AddThingRecord(std::move(rec));
    }

    int SpawnTempLight(LandscapeRenderer& renderer, const DirectX::XMFLOAT3& wp, float r, float g, float b, float innerR, float outerR, float flicker, const std::string& scriptName) {
        auto& objs = renderer.GetObjects();
        if (objs.GetTngFiles().empty()) return -1;
        int mapIdx = objs.FindMapIndexForWorldPos(wp.x, wp.z);
        if (mapIdx < 0) mapIdx = 0;
        const auto& fm = objs.GetTngFiles()[mapIdx];
        float sx = (std::fabs(fm.stepX) > 1e-5f) ? fm.stepX : 1.0f;
        float sz = (std::fabs(fm.stepZ) > 1e-5f) ? fm.stepZ : 1.0f;

        // Normalize 0..255 vs 0..1 inputs
        if (r > 1.0f || g > 1.0f || b > 1.0f) {
            r /= 255.0f; g /= 255.0f; b /= 255.0f;
        }
        int ir = static_cast<int>(std::clamp(r, 0.0f, 1.0f) * 255.0f);
        int ig = static_cast<int>(std::clamp(g, 0.0f, 1.0f) * 255.0f);
        int ib = static_cast<int>(std::clamp(b, 0.0f, 1.0f) * 255.0f);

        TngThingRecord rec;
        rec.mapIndex = mapIdx;
        rec.sectionName = "NULL";
        rec.category = "Marker";
        rec.player = -1;
        rec.uid = objs.GenerateUniqueThingUID();
        rec.defType = "MARKER_LIGHT";
        rec.scriptName = scriptName.empty() ? "NULL" : scriptName;
        rec.scriptData = "\"NULL\"";
        rec.posFable = { (wp.x - fm.baseX) / sx, (wp.z - fm.baseZ) / sz, wp.y };
        rec.fwdFable = { 0.0f, 1.0f, 0.0f };
        rec.upFable = { 0.0f, 0.0f, 1.0f };

        TngCtcBlock& lc = rec.GetOrAddCtc("CTCLight");
        lc.SetProp("Active", "TRUE");
        lc.SetProp("Overridden", "TRUE");
        lc.SetProp("Colour.R", std::to_string(ir));
        lc.SetProp("Colour.G", std::to_string(ig));
        lc.SetProp("Colour.B", std::to_string(ib));
        lc.SetProp("InnerRadius", std::to_string((std::max)(0.0f, innerR)));
        lc.SetProp("OuterRadius", std::to_string((std::max)(0.2f, outerR)));
        lc.SetProp("Flicker", std::to_string(std::clamp(flicker, 0.0f, 1.0f)));
        lc.SetProp("Inverted", "FALSE");

        int newIdx = objs.AddThingRecord(std::move(rec));
        if (newIdx >= 0) {
            objs.SetThingHidden(newIdx, true); // hide marker mesh, keep dynamic light active
        }
        return newIdx;
    }

    // Resolves a logical animation name (from Creature/Object .def) or direct bank name to a graphics.big entry index.
    // Respects Animation.StartGroup(...) like Fable's GetRandomAnimationFromCreature (creature_mode_stand_base.cpp:219-242):
    // 1) preferredGroup (e.g. "STAND") non-combat -> 2) ungrouped non-combat -> 3) ungrouped any -> 4) any group -> 5) direct bank lookup.
    int ResolveAnimBankIndex(
        int thingIdx,
        const std::string& logicalOrBankName,
        const LandscapeRenderer& renderer,
        const TerrainAssets& assets,
        std::string& outResolvedName,
        const std::string& preferredGroup = "")
    {
        if (!animBank_.EnsureBankLoaded(assets.GetGameRoot())) return -1;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        if (thingIdx < 0 || thingIdx >= static_cast<int>(recs.size())) return -1;

        std::string wantUp = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(logicalOrBankName));
        if (wantUp.empty() || wantUp == "NULL") return -1;
        std::string prefGrpUp = CutsceneLibrary::ToUpper(preferredGroup);

        auto tryLookup = [&](const std::string& candidate) -> int {
            std::string cu = CutsceneLibrary::ToUpper(candidate);
            auto it = animBank_.nameToIndex.find(cu);
            if (it != animBank_.nameToIndex.end()) { outResolvedName = candidate; return it->second; }
            if (cu.rfind("ANIM_", 0) != 0) {
                auto it2 = animBank_.nameToIndex.find("ANIM_" + cu);
                if (it2 != animBank_.nameToIndex.end()) { outResolvedName = "ANIM_" + candidate; return it2->second; }
            }
            else {
                auto it3 = animBank_.nameToIndex.find(cu.substr(5));
                if (it3 != animBank_.nameToIndex.end()) { outResolvedName = candidate.substr(5); return it3->second; }
            }
            return -1;
        };

        // 1. Look up in the Thing's .def Animation table with Fable's exact group filter precedence
        if (const auto* def = assets.objectDefs.Find(recs[thingIdx].defType)) {
            auto scanPass = [&](int pass) -> int {
                for (int i = static_cast<int>(def->animations.size()) - 1; i >= 0; --i) {
                    const auto& ae = def->animations[static_cast<size_t>(i)];
                    bool nameMatch = (CutsceneLibrary::ToUpper(ae.logicalName) == wantUp ||
                                      CutsceneLibrary::ToUpper(ae.bankAnimName) == wantUp);
                    if (!nameMatch) continue;
                    if (pass == 0) {
                        if (prefGrpUp.empty() || ae.group != prefGrpUp || ae.isCombat) continue;
                    }
                    else if (pass == 1) {
                        if (!ae.group.empty() || ae.isCombat) continue;
                    }
                    else if (pass == 2) {
                        if (!ae.group.empty()) continue;
                    }
                    int idx = tryLookup(ae.bankAnimName);
                    if (idx >= 0) return idx;
                }
                return -1;
            };
            for (int pass = 0; pass < 4; ++pass) {
                int idx = scanPass(pass);
                if (idx >= 0) return idx;
            }
        }

        // 2. Fallback: direct lookup in graphics.big
        return tryLookup(logicalOrBankName);
    }

    void SnapshotPrevAnimForBlend(CutsceneActorState& st, float blendDurSec) {
        if (st.animActive && st.animData.IsParsed && blendDurSec > 0.005f) {
            st.hasPrevAnim = true;
            st.prevAnimData = st.animData;
            st.prevAnimType = st.animType;
            st.prevAnimTime = st.animTime;
            st.prevAnimLooping = st.animLooping;
            st.blendElapsed = 0.0f;
            st.blendDuration = blendDurSec;
        }
        else {
            st.hasPrevAnim = false;
            st.blendElapsed = 0.0f;
            st.blendDuration = 0.0f;
        }
    }

    float GetActorRenderScale(int thingIdx, const LandscapeRenderer& renderer, const TerrainAssets& assets) const {
        float scale = 1.0f;
        const auto& recs = renderer.GetObjects().GetTngRecords();
        if (thingIdx >= 0 && thingIdx < static_cast<int>(recs.size())) {
            if (recs[thingIdx].hasObjectScale && recs[thingIdx].objectScale > 0.05f) {
                scale *= recs[thingIdx].objectScale;
            }
            if (const auto* def = assets.objectDefs.Find(recs[thingIdx].defType)) {
                if (def->hasRenderSizeX && def->renderSizeX > 0.05f) scale *= def->renderSizeX;
            }
        }
        return scale;
    }

    bool LoadAnimIntoActorState(
        CutsceneActorState& st,
        const std::string& logicalOrBankName,
        int loopCount,
        bool isLocomotion,
        bool isIdle,
        float blendDurSec,
        LandscapeRenderer& renderer,
        TerrainAssets& assets,
        float speedScale = 1.0f,
        const std::string& preferredGroup = "",
        float cycleMetresOverride = 0.0f)
    {
        if (st.thingIdx < 0) return false;
        std::string resolvedName;
        int eIdx = ResolveAnimBankIndex(st.thingIdx, logicalOrBankName, renderer, assets, resolvedName, preferredGroup);
        if (eIdx < 0) return false;
        const CachedAnimEntry* ce = animBank_.GetOrLoadCachedAnimation(eIdx);
        if (!ce || !ce->data.IsParsed) return false;

        // Preserve previous pose for smooth cross-fading when switching animations
        if (st.animEntryIdx != eIdx) {
            SnapshotPrevAnimForBlend(st, blendDurSec);
        }

        st.animLogicalKey = CutsceneLibrary::ToUpper(logicalOrBankName);
        st.animPreferredGroup = CutsceneLibrary::ToUpper(preferredGroup);
        st.animBankName = resolvedName;
        st.animEntryIdx = eIdx;
        st.animData = ce->data;
        st.animType = ce->animType;
        st.animTime = 0.0f;
        st.animSpeedScale = std::clamp(speedScale, 0.2f, 3.0f);
        st.animMoveCycleMetres = cycleMetresOverride;
        float fps = (ce->sampleFps > 1.0f) ? ce->sampleFps : 30.0f;
        float trackDur = static_cast<float>(ce->maxFrames) / fps;
        st.animDuration = (st.animData.Duration > 0.05f) ? st.animData.Duration : (std::max)(0.1f, trackDur);
        st.animActive = true;
        st.animLooping = (loopCount < 0 || loopCount > 1 || isLocomotion || isIdle);
        st.isLocomotionAnim = isLocomotion;
        st.isIdleAnim = isIdle;
        st.remainingLoops = loopCount;

        float blendA = (st.hasPrevAnim && st.blendDuration > 1e-4f) ? 0.0f : 1.0f;
        renderer.GetObjects().ApplyAnimationToThing(
            st.thingIdx, st.animData, st.animType, 0.0f, st.animLooping,
            st.hasPrevAnim ? &st.prevAnimData : nullptr, st.prevAnimType, st.prevAnimTime, st.prevAnimLooping, blendA);
        return true;
    }

    bool StartCreatureAnimAction(
        CutsceneActorState& st,
        const CreatureAnimAction& act,
        LandscapeRenderer& renderer,
        TerrainAssets& assets)
    {
        st.holdingLastFrame = false;
        if (!LoadAnimIntoActorState(st, act.logicalOrBankName, act.loopCount, false, false, 0.16f, renderer, assets, 1.0f, "")) {
            st.hasCreatureAnim = false;
            return false;
        }
        st.hasCreatureAnim = true;
        st.activeCreatureAnim = act;
        return true;
    }

    // Continuously drives Fable's CModeStandBase locomotion animation (creature_mode_stand_base.cpp:452-589).
    // IMPORTANT: .SneakTo (AI_MOVEMENT_SNEAKING) moves at 0.5 * MaxWalkingSpeed using ST_WALK (NEVER ST_SNEAK!).
    void EnsureLocomotionAnim(CutsceneActorState& st, LandscapeRenderer& renderer, TerrainAssets& assets) {
        static const char* kRunNames[]  = { "ST_RUN",  "RUN",  "ST_JOG", "JOG", "ST_WALK", "WALK" };
        static const char* kJogNames[]  = { "ST_JOG",  "JOG",  "ST_RUN", "RUN", "ST_WALK", "WALK" };
        static const char* kWalkNames[] = { "ST_WALK", "WALK", "ST_SLOW_WALK", "WALK_NORMAL" };

        const char* const* list = kWalkNames;
        size_t cnt = sizeof(kWalkNames) / sizeof(kWalkNames[0]);
        if (st.moveKind == "RUN") {
            if (st.moveSpeed <= st.defaultWalkSpeed * 1.05f) {
                list = kWalkNames; cnt = sizeof(kWalkNames) / sizeof(kWalkNames[0]);
            }
            else if (st.moveSpeed <= st.defaultJogSpeed * 1.05f && st.defaultJogSpeed < st.defaultRunSpeed * 0.92f) {
                list = kJogNames; cnt = sizeof(kJogNames) / sizeof(kJogNames[0]);
            }
            else {
                list = kRunNames; cnt = sizeof(kRunNames) / sizeof(kRunNames[0]);
            }
        }
        else if (st.moveKind == "WALK" && st.moveSpeed > st.defaultWalkSpeed * 1.65f) {
            list = kJogNames; cnt = sizeof(kJogNames) / sizeof(kJogNames[0]);
        }

        const std::string prefGroup = st.locomotionGroupOverride.empty() ? std::string("STAND") : st.locomotionGroupOverride;
        const std::string wantPrimaryKey = list[0];
        if (st.animActive && st.isLocomotionAnim &&
            st.animLogicalKey == wantPrimaryKey &&
            st.animPreferredGroup == CutsceneLibrary::ToUpper(prefGroup))
        {
            return;
        }

        for (size_t i = 0; i < cnt; ++i) {
            float cycleMetres = 0.0f;
            float natSpeed = ComputeAnimSpeedMps(st.thingIdx, list[i], prefGroup, renderer, assets, &cycleMetres);
            if (st.animActive && st.isLocomotionAnim &&
                st.animLogicalKey == CutsceneLibrary::ToUpper(list[i]) &&
                st.animPreferredGroup == CutsceneLibrary::ToUpper(prefGroup))
            {
                st.animMoveCycleMetres = cycleMetres;
                st.animSpeedScale = (natSpeed > 0.1f) ? std::clamp(st.moveSpeed / natSpeed, 0.35f, 2.5f) : 1.0f;
                return;
            }
            float spdScale = (natSpeed > 0.1f) ? std::clamp(st.moveSpeed / natSpeed, 0.35f, 2.5f) : 1.0f;
            if (LoadAnimIntoActorState(st, list[i], -1, true, false, 0.18f, renderer, assets, spdScale, prefGroup, cycleMetres)) {
                return;
            }
        }
    }

    // Continuously drives Fable's CModeStandBase idle animation so stationary creatures breathe instead of snapping to T-pose.
    void EnsureIdleAnim(CutsceneActorState& st, LandscapeRenderer& renderer, TerrainAssets& assets) {
        if (!st.isCreature || st.idleLookupFailed) return;
        const std::string prefGroup = st.locomotionGroupOverride.empty() ? std::string("STAND") : st.locomotionGroupOverride;
        if (st.animActive && st.isIdleAnim && st.animPreferredGroup == CutsceneLibrary::ToUpper(prefGroup)) return;

        static const char* kIdleNames[] = { "ST_IDLE_SUBTLE", "ST_IDLE", "ST_POSE", "DEFAULT" };
        for (const char* nm : kIdleNames) {
            if (LoadAnimIntoActorState(st, nm, -1, false, true, 0.22f, renderer, assets, 1.0f, prefGroup)) {
                return;
            }
        }
        st.idleLookupFailed = true;
    }

    void ClearActorAllActions(CutsceneActorState& st, bool clearCreatureAnim = true) {
        st.scriptQueue.clear();
        st.moving = false;
        st.sliding = false;
        st.followingThing = false;
        st.followTargetIdx = -1;
        st.waypoints.clear();
        st.currentWaypointIdx = 0;
        if (clearCreatureAnim) {
            st.hasCreatureAnim = false;
            st.creatureAnimQueue.clear();
            st.holdingLastFrame = false;
            if (!st.isCreature) {
                st.animActive = false;
            }
        }
    }

    // Mirrors CScriptGameResourceObjectScriptedThing::PlayAnimation / PlayCombatAnimation / PlayLoopingAnimation
    // (script_resource_object_scripted_thing.cpp:440-493 & tc_scripted_control.cpp:1888-1964)
    void EnqueueScriptPlayAnim(
        const std::string& actorKey,
        int thingIdx,
        const CreatureAnimAction& animAct,
        bool overwrite,
        bool addAsQueuedCreatureAction,
        bool waitForFinish,
        LandscapeRenderer& renderer,
        TerrainAssets& assets)
    {
        auto& st = GetOrInitActorState(actorKey, thingIdx, renderer, assets);
        if (overwrite) {
            ClearActorAllActions(st, true);
        }
        ScriptedActorAction sa;
        sa.kind = EScriptActionKind::PlayAnim;
        sa.anim = animAct;
        sa.addAsQueuedCreatureAction = addAsQueuedCreatureAction;
        sa.waitForAnimFinish = waitForFinish;
        st.scriptQueue.push_back(std::move(sa));
    }

    // Mirrors CScriptGameResourceObjectScriptedThing::MoveToThing (script_resource_object_scripted_thing.cpp:257-269)
    void EnqueueScriptMoveTo(
        const std::string& actorKey,
        int actorIdx,
        const DirectX::XMFLOAT3& targetPos,
        float stopRange,
        const std::string& moveKind,
        bool avoidDynamic,
        bool walkOnGrass,
        bool faceMov,
        int faceAfterIdx,
        LandscapeRenderer& renderer,
        TerrainAssets& assets,
        int targetThingIdx = -1)
    {
        auto& st = GetOrInitActorState(actorKey, actorIdx, renderer, assets);
        ScriptedActorAction sa;
        sa.kind = EScriptActionKind::MoveTo;
        sa.targetWorld = targetPos;
        sa.targetThingIdx = targetThingIdx;
        sa.stopRange = (std::max)(0.08f, stopRange);
        sa.moveKind = moveKind;
        sa.avoidDynamic = avoidDynamic;
        sa.walkOnGrass = walkOnGrass;
        sa.faceMovement = faceMov;
        sa.faceAfterArriveIdx = faceAfterIdx;
        st.scriptQueue.push_back(std::move(sa));
    }

    void EnqueueScriptFollowRoute(
        const std::string& actorKey,
        int actorIdx,
        const std::vector<NavWaypoint>& routeWaypoints,
        const std::string& moveKind,
        LandscapeRenderer& renderer,
        TerrainAssets& assets)
    {
        if (routeWaypoints.empty()) return;
        auto& st = GetOrInitActorState(actorKey, actorIdx, renderer, assets);
        ScriptedActorAction sa;
        sa.kind = EScriptActionKind::FollowRoute;
        sa.precomputedRoute = routeWaypoints;
        sa.targetWorld = routeWaypoints.back().posDX;
        sa.stopRange = 0.35f;
        sa.moveKind = moveKind;
        sa.avoidDynamic = true;
        sa.walkOnGrass = true;
        sa.faceMovement = true;
        st.scriptQueue.push_back(std::move(sa));
    }

    void AttachHeldItemToActor(CutsceneActorState& st, const std::string& itemDefName, bool rightHand, LandscapeRenderer& renderer, TerrainAssets& assets) {
        int& slotIdx = rightHand ? st.rightHandThingIdx : st.leftHandThingIdx;
        if (slotIdx >= 0) {
            renderer.GetObjects().SetThingHidden(slotIdx, true);
            slotIdx = -1;
        }
        if (IsNullArg(itemDefName)) return;

        DirectX::XMFLOAT3 pos = {};
        std::string dummyName = rightHand ? "DUMMY_HAND_R" : "DUMMY_HAND_L";
        if (!renderer.GetObjects().GetThingDummyWorldPos(st.thingIdx, dummyName, pos)) {
            if (GetThingWorldPos(st.thingIdx, renderer, pos)) {
                pos.y += 1.0f;
            }
        }
        int itemIdx = SpawnTempActor(renderer, assets, itemDefName, pos, "");
        if (itemIdx >= 0) {
            slotIdx = itemIdx;
        }
    }

    void TriggerSubtitle(const std::string& textTag, const std::string& gameRoot, ETextGroupSelect sel = ETextGroupSelect::None, bool overFade = false) {
        std::string spk, txt;
        if (textBank_.ResolveTag(gameRoot, textTag, spk, txt, sel) && !txt.empty()) {
            activeSubtitle = txt;
        }
        else {
            activeSubtitle = textTag;
        }
        displaySubtitlesOverFades = overFade || displaySubtitlesOverFades;
        subtitleTimer = std::clamp(1.6f + static_cast<float>(activeSubtitle.size()) * 0.052f, 1.8f, 7.5f);
    }

    void PlayNextConversationLine(LandscapeRenderer& renderer, const std::string& gameRoot) {
        if (conversationQueue_.empty()) {
            conversationActive_ = false;
            return;
        }
        CutsceneConversationLine line = conversationQueue_.front();
        conversationQueue_.pop_front();
        conversationActive_ = true;
        if (line.speakerIdx >= 0 && line.listenerIdx >= 0 && line.speakerIdx != line.listenerIdx) {
            // Turn speaker gently toward listener if not currently moving
            bool isMoving = false;
            for (const auto& kv : actorStates_) {
                if (kv.second.thingIdx == line.speakerIdx && kv.second.moving) { isMoving = true; break; }
            }
            if (!isMoving) FaceThingTowards(line.speakerIdx, line.listenerIdx, renderer, true);
        }
        TriggerSubtitle(line.textTag, gameRoot, line.groupSelect, line.displayOverFade);
    }

    bool UpdateBlockingTasks(float dt, LandscapeRenderer& renderer, TerrainAssets& assets) {
        // 1. Blocking Entity Alpha Fade (.FadeIn / .FadeOut / .FadeCross / FadeThingIn / FadeThingOut)
        if (activeFadeTask_.active) {
            activeFadeTask_.elapsed += dt;
            float t = (activeFadeTask_.duration > 1e-4f)
                ? std::clamp(activeFadeTask_.elapsed / activeFadeTask_.duration, 0.0f, 1.0f)
                : 1.0f;
            auto& objs = renderer.GetObjects();
            if (activeFadeTask_.crossFade) {
                float a1 = 1.0f - t;
                float a2 = t;
                if (activeFadeTask_.thing1Idx >= 0) {
                    objs.SetThingHidden(activeFadeTask_.thing1Idx, a1 <= 0.005f);
                    objs.SetThingAlpha(activeFadeTask_.thing1Idx, a1);
                }
                if (activeFadeTask_.thing2Idx >= 0) {
                    objs.SetThingHidden(activeFadeTask_.thing2Idx, a2 <= 0.005f);
                    objs.SetThingAlpha(activeFadeTask_.thing2Idx, a2);
                }
            }
            else {
                float a = activeFadeTask_.startAlpha + (activeFadeTask_.endAlpha - activeFadeTask_.startAlpha) * t;
                if (activeFadeTask_.thing1Idx >= 0) {
                    objs.SetThingHidden(activeFadeTask_.thing1Idx, a <= 0.005f);
                    objs.SetThingAlpha(activeFadeTask_.thing1Idx, a);
                }
                if (activeFadeTask_.thing2Idx >= 0) {
                    objs.SetThingHidden(activeFadeTask_.thing2Idx, a <= 0.005f);
                    objs.SetThingAlpha(activeFadeTask_.thing2Idx, a);
                }
            }
            if (t >= 1.0f) activeFadeTask_.active = false;
            return true;
        }

        // 2. Blocking SlideTeleport
        if (activeSlideTask_.active) {
            activeSlideTask_.elapsed += dt;
            float t = (activeSlideTask_.duration > 1e-4f)
                ? std::clamp(activeSlideTask_.elapsed / activeSlideTask_.duration, 0.0f, 1.0f)
                : 1.0f;
            DirectX::XMFLOAT3 p = {
                activeSlideTask_.startPos.x + (activeSlideTask_.endPos.x - activeSlideTask_.startPos.x) * t,
                activeSlideTask_.startPos.y + (activeSlideTask_.endPos.y - activeSlideTask_.startPos.y) * t,
                activeSlideTask_.startPos.z + (activeSlideTask_.endPos.z - activeSlideTask_.startPos.z) * t
            };
            SetThingWorldPos(activeSlideTask_.thingIdx, renderer, p);
            if (activeSlideTask_.rotate) {
                SetThingYaw(activeSlideTask_.thingIdx, renderer, activeSlideTask_.startYaw + activeSlideTask_.yawDelta * t);
            }
            if (t >= 1.0f) activeSlideTask_.active = false;
            return true;
        }

        // 3. Blocking CameraRig
        if (activeCamRigTask_.active) {
            activeCamRigTask_.elapsed += dt;
            DirectX::XMFLOAT3 tp;
            if (GetThingWorldPos(activeCamRigTask_.rigTargetIdx, renderer, tp)) {
                DirectX::XMFLOAT3 cp = {
                    tp.x + activeCamRigTask_.offsetDX.x,
                    tp.y + activeCamRigTask_.offsetDX.y,
                    tp.z + activeCamRigTask_.offsetDX.z
                };
                SetThingWorldPos(activeCamRigTask_.camIdx, renderer, cp);
                activeCamThingIdx_ = activeCamRigTask_.camIdx;
                camSplineTime_ = 0.0f;
                UpdateCamera(0.0f, renderer);
            }
            if (activeCamRigTask_.elapsed >= activeCamRigTask_.duration) {
                activeCamRigTask_.active = false;
            }
            return true;
        }

        // 4. Blocking Staggered CrowdAnimate / CrowdCombatAnimate
        if (activeCrowdAnimTask_.active) {
            activeCrowdAnimTask_.elapsed += dt;
            while (activeCrowdAnimTask_.elapsed >= activeCrowdAnimTask_.nextTriggerTime &&
                   activeCrowdAnimTask_.elapsed < activeCrowdAnimTask_.duration &&
                   !activeCrowdAnimTask_.members.empty())
            {
                int n = static_cast<int>(activeCrowdAnimTask_.members.size());
                int pick = 0;
                if (activeCrowdAnimTask_.sequential) {
                    pick = activeCrowdAnimTask_.seqCursor++;
                    if (pick >= n) {
                        if (activeCrowdAnimTask_.loop) {
                            // Wait out remaining duration like Fable line 4094-4137
                            activeCrowdAnimTask_.nextTriggerTime = activeCrowdAnimTask_.duration + 1.0f;
                            break;
                        }
                        pick = 0;
                        activeCrowdAnimTask_.seqCursor = 1;
                    }
                }
                else {
                    pick = std::rand() % n;
                }
                const std::string& mk = activeCrowdAnimTask_.members[static_cast<size_t>(pick)];
                int aIdx = FindThingByName(mk, renderer);
                if (aIdx >= 0) {
                    auto it = actorStates_.find(mk);
                    bool busy = (it != actorStates_.end() && (it->second.moving || (it->second.hasCreatureAnim && it->second.remainingLoops != -1)));
                    if (!busy || activeCrowdAnimTask_.overwrite) {
                        CreatureAnimAction act;
                        act.logicalOrBankName = activeCrowdAnimTask_.animName;
                        act.loopCount = activeCrowdAnimTask_.loop ? activeCrowdAnimTask_.loopCount : 1;
                        act.useMovement = activeCrowdAnimTask_.combat;
                        act.isCombatAnim = activeCrowdAnimTask_.combat;
                        EnqueueScriptPlayAnim(mk, aIdx, act, activeCrowdAnimTask_.overwrite, activeCrowdAnimTask_.queue, true, renderer, assets);
                    }
                }
                float rAdd = (activeCrowdAnimTask_.randomRange > 0.001f)
                    ? (static_cast<float>(std::rand() % 1000) / 1000.0f) * activeCrowdAnimTask_.randomRange
                    : 0.0f;
                activeCrowdAnimTask_.nextTriggerTime += activeCrowdAnimTask_.interval + rAdd;
            }
            if (activeCrowdAnimTask_.elapsed >= activeCrowdAnimTask_.duration) {
                activeCrowdAnimTask_.active = false;
            }
            return true;
        }

        // 5. Blocking CrowdTeleportRipple
        if (activeCrowdRippleTask_.active) {
            activeCrowdRippleTask_.elapsed += dt;
            if (activeCrowdRippleTask_.elapsed >= activeCrowdRippleTask_.preDelay && !activeCrowdRippleTask_.members.empty()) {
                activeCrowdRippleTask_.stepCooldown -= dt;
                if (activeCrowdRippleTask_.stepCooldown <= 0.0f) {
                    activeCrowdRippleTask_.stepCooldown = 1.0f / 15.0f;
                    int mIdx = FindThingByName(activeCrowdRippleTask_.markerPrefix + std::to_string(activeCrowdRippleTask_.nextMarkerIdx), renderer);
                    if (mIdx >= 0) {
                        int n = static_cast<int>(activeCrowdRippleTask_.members.size());
                        int memI = activeCrowdRippleTask_.nextMemberIdx % n;
                        int aIdx = FindThingByName(activeCrowdRippleTask_.members[static_cast<size_t>(memI)], renderer);
                        DirectX::XMFLOAT3 mp;
                        if (aIdx >= 0 && GetThingWorldPos(mIdx, renderer, mp)) {
                            // Check roughly if member is behind camera or off-screen before teleporting
                            DirectX::XMFLOAT3 ap;
                            bool offScreen = true;
                            if (GetThingWorldPos(aIdx, renderer, ap)) {
                                DirectX::XMFLOAT3 camFwd = ThingEditor::GetEditorCamForwardDX(renderer);
                                DirectX::XMFLOAT3 toA = { ap.x - renderer.camPos.x, ap.y - renderer.camPos.y, ap.z - renderer.camPos.z };
                                float len = std::sqrt(toA.x * toA.x + toA.y * toA.y + toA.z * toA.z);
                                if (len > 0.5f) {
                                    float dot = (toA.x * camFwd.x + toA.y * camFwd.y + toA.z * camFwd.z) / len;
                                    if (dot > 0.65f && len < 35.0f) offScreen = false;
                                }
                            }
                            if (offScreen) {
                                SetThingWorldPos(aIdx, renderer, mp);
                                CopyThingOrientation(aIdx, mIdx, renderer);
                                activeCrowdRippleTask_.nextMarkerIdx++;
                                activeCrowdRippleTask_.nextMemberIdx++;
                            }
                        }
                    }
                }
            }
            if (activeCrowdRippleTask_.elapsed >= activeCrowdRippleTask_.duration) {
                activeCrowdRippleTask_.active = false;
            }
            return true;
        }

        // 6. Blocking Staggered CrowdKill
        if (activeCrowdKillTask_.active) {
            activeCrowdKillTask_.elapsed += dt;
            activeCrowdKillTask_.accum += dt;
            while (activeCrowdKillTask_.cursor < activeCrowdKillTask_.thingIndices.size() &&
                   activeCrowdKillTask_.accum >= activeCrowdKillTask_.stepInterval)
            {
                activeCrowdKillTask_.accum -= activeCrowdKillTask_.stepInterval;
                int aIdx = activeCrowdKillTask_.thingIndices[activeCrowdKillTask_.cursor++];
                if (aIdx >= 0) renderer.GetObjects().SetThingHidden(aIdx, true);
            }
            if (activeCrowdKillTask_.elapsed >= activeCrowdKillTask_.duration &&
                activeCrowdKillTask_.cursor >= activeCrowdKillTask_.thingIndices.size())
            {
                activeCrowdKillTask_.active = false;
            }
            return true;
        }

        return false;
    }

    void UpdateActors(float dt, LandscapeRenderer& renderer, TerrainAssets& assets) {
        auto& objs = renderer.GetObjects();

        // Build dynamic obstacle agent snapshot once per frame for smooth creature avoidance
        std::vector<NavObstacleAgent> avoidanceAgents;
        if (dt > 0.0f && !actorStates_.empty()) {
            avoidanceAgents.reserve(actorStates_.size());
            const auto& things = objs.GetThings();
            for (const auto& kv : actorStates_) {
                const auto& as = kv.second;
                if (as.thingIdx >= 0 && as.thingIdx < static_cast<int>(things.size())) {
                    avoidanceAgents.push_back({ as.thingIdx, things[as.thingIdx].worldPos, as.navRadius, as.collidable });
                }
            }
        }

        for (auto& kv : actorStates_) {
            auto& st = kv.second;
            if (st.thingIdx < 0) continue;

            // 1. Non-blocking SlideTeleport interpolation
            if (st.sliding && dt > 0.0f) {
                st.slideElapsed += dt;
                float t = (st.slideDuration > 1e-4f) ? std::clamp(st.slideElapsed / st.slideDuration, 0.0f, 1.0f) : 1.0f;
                DirectX::XMFLOAT3 p = {
                    st.moveStartWorld.x + (st.moveTargetWorld.x - st.moveStartWorld.x) * t,
                    st.moveStartWorld.y + (st.moveTargetWorld.y - st.moveStartWorld.y) * t,
                    st.moveStartWorld.z + (st.moveTargetWorld.z - st.moveStartWorld.z) * t
                };
                if (st.slideRotate) {
                    SetThingPosAndYaw(st.thingIdx, renderer, p, st.slideStartYaw + st.slideYawDelta * t);
                }
                else {
                    SetThingWorldPos(st.thingIdx, renderer, p);
                }
                if (t >= 1.0f) st.sliding = false;
            }

            // 2. Layer 1: CTCScriptedControl FIFO Action Queue (tc_scripted_control.cpp)
            st.lastFrameMoveDist = 0.0f;
            int actionGuard = 8;
            while (!st.scriptQueue.empty() && actionGuard-- > 0) {
                auto& act = st.scriptQueue.front();

                if (act.kind == EScriptActionKind::PlayAnim) {
                    if (!act.dispatched) {
                        act.dispatched = true;
                        if (act.addAsQueuedCreatureAction && st.hasCreatureAnim) {
                            st.creatureAnimQueue.push_back(act.anim);
                        }
                        else {
                            StartCreatureAnimAction(st, act.anim, renderer, assets);
                        }
                        if (!act.waitForAnimFinish) {
                            st.scriptQueue.pop_front();
                            continue;
                        }
                    }
                    else {
                        if (!st.hasCreatureAnim && st.creatureAnimQueue.empty()) {
                            st.scriptQueue.pop_front();
                            continue;
                        }
                    }
                    break;
                }

                if (act.kind == EScriptActionKind::MoveTo || act.kind == EScriptActionKind::FollowRoute) {
                    // Exact Fable CActionMoveTo::Update (tc_scripted_control.cpp:861): wait until any active CreatureAction finishes!
                    if (st.hasCreatureAnim) break;

                    if (!act.activated) {
                        act.activated = true;
                        st.holdingLastFrame = false;
                        st.moving = true;
                        st.moveKind = act.moveKind;
                        // Retail Fable (tc_creature_navigation.cpp:723-734): SNEAK = 0.5 * MaxWalkingSpeed!
                        st.moveSpeed = (act.moveKind == "RUN") ? st.runSpeed : ((act.moveKind == "SNEAK") ? (st.walkSpeed * 0.5f) : st.walkSpeed);
                        st.avoidDynamic = act.avoidDynamic;
                        st.walkOnGrass = act.walkOnGrass;
                        st.faceMovement = act.faceMovement;
                        st.faceAfterArriveIdx = act.faceAfterArriveIdx;
                        st.moveStopRange = act.stopRange;
                        st.moveTargetThingIdx = act.targetThingIdx;
                        st.moveTargetWorld = act.targetWorld;
                        if (act.targetThingIdx >= 0) {
                            DirectX::XMFLOAT3 dynP;
                            if (GetThingWorldPos(act.targetThingIdx, renderer, dynP)) st.moveTargetWorld = dynP;
                        }
                        st.repathTimer = 0.0f;
                        st.currentWaypointIdx = 0;

                        if (act.kind == EScriptActionKind::FollowRoute && !act.precomputedRoute.empty()) {
                            st.waypoints = act.precomputedRoute;
                        }
                        else {
                            DirectX::XMFLOAT3 curPos = st.moveTargetWorld;
                            GetThingWorldPos(st.thingIdx, renderer, curPos);
                            st.waypoints.clear();
                            // Static .lev quadtree navigation is ALWAYS enabled!
                            navGrid_.FindPath(curPos, st.moveTargetWorld, st.walkOnGrass, renderer, st.waypoints, st.navRadius, st.minPathCost, st.maxPathCost);
                        }
                    }

                    // Advance movement along .lev quadtree waypoints
                    if (dt > 0.0f) {
                        DirectX::XMFLOAT3 cur;
                        if (GetThingWorldPos(st.thingIdx, renderer, cur)) {
                            if (st.moveTargetThingIdx >= 0) {
                                st.repathTimer -= dt;
                                if (st.repathTimer <= 0.0f) {
                                    DirectX::XMFLOAT3 dynTgt;
                                    if (GetThingWorldPos(st.moveTargetThingIdx, renderer, dynTgt)) {
                                        float mdx = dynTgt.x - st.moveTargetWorld.x;
                                        float mdz = dynTgt.z - st.moveTargetWorld.z;
                                        if (mdx * mdx + mdz * mdz > 0.45f * 0.45f) {
                                            st.moveTargetWorld = dynTgt;
                                            st.waypoints.clear();
                                            st.currentWaypointIdx = 0;
                                            navGrid_.FindPath(cur, dynTgt, st.walkOnGrass, renderer, st.waypoints, st.navRadius, st.minPathCost, st.maxPathCost);
                                        }
                                    }
                                    st.repathTimer = 0.45f;
                                }
                            }

                            float finDx = st.moveTargetWorld.x - cur.x;
                            float finDz = st.moveTargetWorld.z - cur.z;
                            float finDist = std::sqrt(finDx * finDx + finDz * finDz);
                            bool atFinalSegment = (st.waypoints.empty() || st.currentWaypointIdx + 1 >= st.waypoints.size());

                            if (atFinalSegment && finDist <= st.moveStopRange) {
                                st.moving = false;
                                st.waypoints.clear();
                                st.currentWaypointIdx = 0;
                                if (st.faceAfterArriveIdx >= 0) {
                                    FaceThingTowards(st.thingIdx, st.faceAfterArriveIdx, renderer, true);
                                    st.faceAfterArriveIdx = -1;
                                }
                                st.scriptQueue.pop_front();
                                continue;
                            }

                            // Advance through intermediate waypoints smoothly
                            while (st.currentWaypointIdx + 1 < st.waypoints.size()) {
                                const auto& wp = st.waypoints[st.currentWaypointIdx].posDX;
                                float wdx = wp.x - cur.x;
                                float wdz = wp.z - cur.z;
                                if (wdx * wdx + wdz * wdz <= 0.28f * 0.28f) {
                                    st.currentWaypointIdx++;
                                }
                                else break;
                            }

                            DirectX::XMFLOAT3 curTarget = (!st.waypoints.empty() && st.currentWaypointIdx < st.waypoints.size())
                                ? st.waypoints[st.currentWaypointIdx].posDX
                                : st.moveTargetWorld;
                            uint8_t curNavLayer = (!st.waypoints.empty() && st.currentWaypointIdx < st.waypoints.size())
                                ? st.waypoints[st.currentWaypointIdx].navLayer
                                : 0u;
                            bool isLastWp = (st.waypoints.empty() || st.currentWaypointIdx + 1 >= st.waypoints.size());

                            float dx = curTarget.x - cur.x;
                            float dz = curTarget.z - cur.z;
                            float dist = std::sqrt(dx * dx + dz * dz);
                            float step = st.moveSpeed * dt;

                            if (isLastWp && (dist <= st.moveStopRange || dist <= step)) {
                                DirectX::XMFLOAT3 dst = curTarget;
                                if (dist > 1e-4f && st.moveStopRange > 0.1f && dist > st.moveStopRange) {
                                    float frac = (dist - st.moveStopRange) / dist;
                                    dst.x = cur.x + dx * frac;
                                    dst.z = cur.z + dz * frac;
                                }
                                if (st.gravityEnabled && curNavLayer == 0) {
                                    float gh = dst.y;
                                    if (renderer.SampleTerrainHeight(dst.x, dst.z, gh)) dst.y = gh;
                                }
                                float mdx = dst.x - cur.x, mdz = dst.z - cur.z;
                                st.lastFrameMoveDist = std::sqrt(mdx * mdx + mdz * mdz);
                                SetThingWorldPos(st.thingIdx, renderer, dst);
                                st.moving = false;
                                st.waypoints.clear();
                                st.currentWaypointIdx = 0;
                                if (st.faceAfterArriveIdx >= 0) {
                                    FaceThingTowards(st.thingIdx, st.faceAfterArriveIdx, renderer, true);
                                    st.faceAfterArriveIdx = -1;
                                }
                                st.scriptQueue.pop_front();
                                continue;
                            }
                            else if (dist > 1e-4f) {
                                DirectX::XMFLOAT3 dir = { dx / dist, 0.0f, dz / dist };
                                if (st.avoidDynamic && st.collidable && avoidanceAgents.size() > 1) {
                                    dir = CutsceneNavGrid::ApplyDynamicAvoidance(st.thingIdx, cur, dir, st.navRadius, step, avoidanceAgents);
                                }
                                DirectX::XMFLOAT3 nxt = { cur.x + dir.x * step, cur.y, cur.z + dir.z * step };
                                if (st.gravityEnabled && curNavLayer == 0) {
                                    float gh = nxt.y;
                                    if (renderer.SampleTerrainHeight(nxt.x, nxt.z, gh)) nxt.y = gh;
                                }
                                else {
                                    float yFrac = std::clamp(step / (std::max)(0.05f, dist), 0.0f, 1.0f);
                                    nxt.y = cur.y + (curTarget.y - cur.y) * yFrac;
                                }
                                st.lastFrameMoveDist = step;

                                if (st.faceMovement) {
                                    float desiredYaw = std::atan2(dir.x, dir.z);
                                    float curYaw = GetThingYawRad(st.thingIdx, renderer);
                                    float diff = WrapAnglePi(desiredYaw - curYaw);
                                    float maxTurn = 10.0f * dt;
                                    float newYaw = (std::fabs(diff) <= maxTurn) ? desiredYaw : (curYaw + (diff > 0.0f ? maxTurn : -maxTurn));
                                    SetThingPosAndYaw(st.thingIdx, renderer, nxt, newYaw);
                                }
                                else {
                                    SetThingWorldPos(st.thingIdx, renderer, nxt);
                                }
                            }
                        }
                    }
                    break;
                }

                if (act.kind == EScriptActionKind::FollowThing) {
                    if (st.hasCreatureAnim) break;
                    if (dt > 0.0f && act.targetThingIdx >= 0) {
                        DirectX::XMFLOAT3 cur, tgt;
                        if (GetThingWorldPos(st.thingIdx, renderer, cur) && GetThingWorldPos(act.targetThingIdx, renderer, tgt)) {
                            float dx = tgt.x - cur.x, dz = tgt.z - cur.z;
                            float dist = std::sqrt(dx * dx + dz * dz);
                            if (dist > act.stopRange + 0.35f) {
                                st.repathTimer -= dt;
                                std::string kind = (dist > act.stopRange + 3.5f) ? "RUN" : "WALK";
                                st.moveKind = kind;
                                st.moveSpeed = (kind == "RUN") ? st.runSpeed : st.walkSpeed;
                                if (!st.moving || st.repathTimer <= 0.0f) {
                                    st.moveTargetWorld = tgt;
                                    st.moveStopRange = act.stopRange;
                                    st.waypoints.clear();
                                    st.currentWaypointIdx = 0;
                                    navGrid_.FindPath(cur, tgt, false, renderer, st.waypoints, st.navRadius, st.minPathCost, st.maxPathCost);
                                    st.repathTimer = 0.55f;
                                    st.moving = true;
                                }
                            }
                            if (st.moving && !st.waypoints.empty()) {
                                while (st.currentWaypointIdx + 1 < st.waypoints.size()) {
                                    const auto& wp = st.waypoints[st.currentWaypointIdx].posDX;
                                    float wdx = wp.x - cur.x, wdz = wp.z - cur.z;
                                    if (wdx * wdx + wdz * wdz <= 0.28f * 0.28f) st.currentWaypointIdx++;
                                    else break;
                                }
                                const auto& wp = st.waypoints[(std::min)(st.currentWaypointIdx, st.waypoints.size() - 1)];
                                float wdx = wp.posDX.x - cur.x, wdz = wp.posDX.z - cur.z;
                                float wdist = std::sqrt(wdx * wdx + wdz * wdz);
                                if (dist <= act.stopRange) {
                                    st.moving = false;
                                    st.waypoints.clear();
                                }
                                else if (wdist > 1e-4f) {
                                    float step = (std::min)(st.moveSpeed * dt, wdist);
                                    DirectX::XMFLOAT3 dir = { wdx / wdist, 0.0f, wdz / wdist };
                                    if (st.collidable && avoidanceAgents.size() > 1) {
                                        dir = CutsceneNavGrid::ApplyDynamicAvoidance(st.thingIdx, cur, dir, st.navRadius, step, avoidanceAgents);
                                    }
                                    DirectX::XMFLOAT3 nxt = { cur.x + dir.x * step, cur.y, cur.z + dir.z * step };
                                    if (st.gravityEnabled && wp.navLayer == 0) {
                                        float gh = nxt.y;
                                        if (renderer.SampleTerrainHeight(nxt.x, nxt.z, gh)) nxt.y = gh;
                                    }
                                    st.lastFrameMoveDist = step;
                                    float desiredYaw = std::atan2(dir.x, dir.z);
                                    float curYaw = GetThingYawRad(st.thingIdx, renderer);
                                    float diff = WrapAnglePi(desiredYaw - curYaw);
                                    float maxTurn = 10.0f * dt;
                                    float newYaw = (std::fabs(diff) <= maxTurn) ? desiredYaw : (curYaw + (diff > 0.0f ? maxTurn : -maxTurn));
                                    SetThingPosAndYaw(st.thingIdx, renderer, nxt, newYaw);
                                }
                            }
                        }
                    }
                    break;
                }
            }

            // 3. Smooth non-immediate turn (LookAt / LookInDirection with immediate=FALSE)
            if (st.smoothTurnActive && !st.moving && dt > 0.0f) {
                float curYaw = GetThingYawRad(st.thingIdx, renderer);
                float diff = WrapAnglePi(st.targetYawRad - curYaw);
                float maxTurn = 5.5f * dt;
                if (std::fabs(diff) <= maxTurn) {
                    SetThingYaw(st.thingIdx, renderer, st.targetYawRad);
                    st.smoothTurnActive = false;
                }
                else {
                    SetThingYaw(st.thingIdx, renderer, curYaw + (diff > 0.0f ? maxTurn : -maxTurn));
                }
            }

            // 4. Look-at facing
            const bool allowLookNow = !st.moving && (!st.hasCreatureAnim || st.activeCreatureAnim.allowLook);
            if (st.lookAtCamera && allowLookNow) {
                DirectX::XMFLOAT3 pA;
                if (GetThingWorldPos(st.thingIdx, renderer, pA)) {
                    float dx = renderer.camPos.x - pA.x;
                    float dz = renderer.camPos.z - pA.z;
                    if (dx * dx + dz * dz > 1e-4f) SetThingYaw(st.thingIdx, renderer, std::atan2(dx, dz));
                }
            }
            else if (st.lookAtThing && st.lookTargetThingIdx >= 0 && allowLookNow) {
                FaceThingTowards(st.thingIdx, st.lookTargetThingIdx, renderer, true);
            }

            // 5. Layer 2: Creature Action (scripted anim + root motion) OR CModeStandBase (continuous locomotion / idle)
            if (st.hasCreatureAnim && st.animActive && st.animData.IsParsed) {
                float prevAnimT = st.animTime;
                float stepDt = dt * st.animSpeedScale;
                st.animTime += stepDt;

                // Apply Fable root motion (PlayCombatAnim AlwaysUseMovementInAnim or PlayLoopingAnim move=true)
                if ((st.activeCreatureAnim.useMovement || st.activeCreatureAnim.isCombatAnim) &&
                    stepDt > 0.0f && st.animDuration > 1e-4f)
                {
                    float effDt = stepDt;
                    if (st.remainingLoops == 1 && st.animTime > st.animDuration) {
                        effDt = (std::max)(0.0f, st.animDuration - prevAnimT);
                    }
                    float frac = effDt / st.animDuration;
                    DirectX::XMFLOAT3 curPos;
                    if (frac > 0.0f && GetThingWorldPos(st.thingIdx, renderer, curPos)) {
                        float curYaw = GetThingYawRad(st.thingIdx, renderer);
                        // Fable Rotation is in turns (+CCW/left -> negative DX yawRad around +Y)
                        float deltaYaw = -st.animData.Rotation * 6.28318530718f * frac;
                        float newYaw = WrapAnglePi(curYaw + deltaYaw);

                        // Fable local mesh space: -Y = forward, -X = right, +Z = up (centimeters -> meters * scale)
                        float scale = GetActorRenderScale(st.thingIdx, renderer, assets);
                        float mx = st.animData.MovementVector.x * 0.01f * scale * frac;
                        float my = st.animData.MovementVector.y * 0.01f * scale * frac;
                        float mz = st.animData.MovementVector.z * 0.01f * scale * frac;
                        float midYaw = curYaw + deltaYaw * 0.5f;
                        float sy = std::sin(midYaw), cy = std::cos(midYaw);
                        DirectX::XMFLOAT3 cand = {
                            curPos.x + (-my * sy - mx * cy),
                            curPos.y + mz,
                            curPos.z + (-my * cy + mx * sy)
                        };
                        bool posMoved = (mx * mx + my * my + mz * mz > 1e-10f);
                        if (posMoved) {
                            if (st.gravityEnabled) {
                                float gh = cand.y;
                                if (renderer.SampleTerrainHeight(cand.x, cand.z, gh)) cand.y = gh;
                            }
                            // Clamp root motion against .lev nav quadtree when usePhysics == true (per approved plan)
                            if (st.activeCreatureAnim.usePhysics && navGrid_.HasNavData() &&
                                !navGrid_.IsNavigableWorldPos(cand.x, cand.z))
                            {
                                cand = curPos;
                            }
                        }
                        if (posMoved || std::fabs(deltaYaw) > 1e-6f) {
                            SetThingPosAndYaw(st.thingIdx, renderer, cand, newYaw);
                        }
                    }
                }

                if (st.animTime >= st.animDuration) {
                    if (st.remainingLoops < 0) {
                        st.animTime = std::fmod(st.animTime, st.animDuration);
                    }
                    else if (st.remainingLoops > 1) {
                        st.remainingLoops--;
                        st.animTime = std::fmod(st.animTime, st.animDuration);
                    }
                    else {
                        if (!st.creatureAnimQueue.empty()) {
                            CreatureAnimAction nextAct = st.creatureAnimQueue.front();
                            st.creatureAnimQueue.pop_front();
                            StartCreatureAnimAction(st, nextAct, renderer, assets);
                        }
                        else {
                            bool stay = st.activeCreatureAnim.stayOnLastFrame;
                            st.hasCreatureAnim = false;
                            if (stay) {
                                st.holdingLastFrame = true;
                                st.animTime = st.animDuration;
                                st.animLooping = false;
                            }
                            else {
                                // Hand back cleanly to CModeStandBase (idle or locomotion)
                                st.holdingLastFrame = false;
                                if (st.isCreature) {
                                    EnsureIdleAnim(st, renderer, assets);
                                }
                                else {
                                    st.animActive = false;
                                }
                            }
                        }
                    }
                }
            }
            else if (!st.hasCreatureAnim && !st.holdingLastFrame && st.isCreature) {
                // Continuous CModeStandBase update (creature_mode_stand_base.cpp:452-589):
                // Structurally guarantees moving creatures ALWAYS play ST_WALK/ST_JOG/ST_RUN and stationary creatures idle!
                if (st.moving && st.lastFrameMoveDist > 1e-5f) {
                    EnsureLocomotionAnim(st, renderer, assets);
                    if (st.animActive && st.animDuration > 1e-4f) {
                        if (st.animMoveCycleMetres > 0.05f) {
                            st.animTime += (st.lastFrameMoveDist / st.animMoveCycleMetres) * st.animDuration;
                        }
                        else {
                            st.animTime += dt * st.animSpeedScale;
                        }
                        if (st.animTime >= st.animDuration) {
                            st.animTime = std::fmod(st.animTime, st.animDuration);
                        }
                    }
                }
                else {
                    EnsureIdleAnim(st, renderer, assets);
                    if (st.animActive && st.animDuration > 1e-4f && dt > 0.0f) {
                        st.animTime = std::fmod(st.animTime + dt * st.animSpeedScale, st.animDuration);
                    }
                }
            }

            // 6. Advance cross-fade blend & apply skeletal pose to GPU override VB
            if (st.animActive && st.animData.IsParsed) {
                float blendAlpha = 1.0f;
                if (st.hasPrevAnim && st.blendDuration > 1e-4f) {
                    st.blendElapsed += dt;
                    blendAlpha = std::clamp(st.blendElapsed / st.blendDuration, 0.0f, 1.0f);
                    if (blendAlpha >= 0.999f) st.hasPrevAnim = false;
                }
                objs.ApplyAnimationToThing(
                    st.thingIdx, st.animData, st.animType, st.animTime, st.animLooping,
                    st.hasPrevAnim ? &st.prevAnimData : nullptr,
                    st.prevAnimType, st.prevAnimTime, st.prevAnimLooping, blendAlpha);
            }

            // 7. Keep held hand items synced to actor's hand dummy position
            auto syncHandProp = [&](int propIdx, const char* dummyName) {
                if (propIdx < 0) return;
                DirectX::XMFLOAT3 hp;
                if (!objs.GetThingDummyWorldPos(st.thingIdx, dummyName, hp)) {
                    if (!GetThingWorldPos(st.thingIdx, renderer, hp)) return;
                    hp.y += 1.0f;
                }
                SetThingWorldPos(propIdx, renderer, hp);
                CopyThingOrientation(propIdx, st.thingIdx, renderer);
            };
            syncHandProp(st.rightHandThingIdx, "DUMMY_HAND_R");
            syncHandProp(st.leftHandThingIdx, "DUMMY_HAND_L");
        }

        // 8. Sync DummyEffect particles attached to actors
        if (!dummyParticleLinks_.empty()) {
            for (const auto& lnk : dummyParticleLinks_) {
                if (lnk.thingIdx < 0) continue;
                DirectX::XMFLOAT3 wp;
                if (!objs.GetThingDummyWorldPos(lnk.thingIdx, lnk.dummyName, wp)) {
                    if (!GetThingWorldPos(lnk.thingIdx, renderer, wp)) continue;
                    std::string dumUp = CutsceneLibrary::ToUpper(lnk.dummyName);
                    if (dumUp.find("HEAD") != std::string::npos) wp.y += 1.65f;
                    else if (dumUp.find("FOOT") == std::string::npos && dumUp.find("GROUND") == std::string::npos) wp.y += 1.1f;
                }
                renderer.GetParticles().UpdateRuntimeEffectPosition(lnk.runtimeTag, wp);
            }
        }
    }

    void ApplyShakeOffset(DirectX::XMFLOAT3& pos) const {
        if (shakeTimer <= 0.0f) return;
        float env = (shakeTotalDuration > 1e-4f) ? std::clamp(shakeTimer / shakeTotalDuration, 0.0f, 1.0f) : 0.0f;
        float amp = shakeStrength * env * 0.35f;
        pos.x += (std::sin(elapsedSec * 53.0f) + 0.5f * std::cos(elapsedSec * 97.0f)) * amp;
        pos.y += (std::cos(elapsedSec * 61.0f) + 0.5f * std::sin(elapsedSec * 83.0f)) * amp;
        pos.z += std::sin(elapsedSec * 41.0f) * amp * 0.6f;
    }

    void UpdateCamera(float dt, LandscapeRenderer& renderer) {
        if (shakeTimer > 0.0f) shakeTimer = (std::max)(0.0f, shakeTimer - dt);

        if (activeCamThingIdx_ >= 0) {
            float prevT = camSplinePrevTime_;
            camSplinePrevTime_ = camSplineTime_;
            camSplineTime_ += dt;

            const auto& recs = renderer.GetObjects().GetTngRecords();
            const auto& things = renderer.GetObjects().GetThings();
            if (activeCamThingIdx_ < static_cast<int>(recs.size()) && activeCamThingIdx_ < static_cast<int>(things.size())) {
                DirectX::XMFLOAT3 basePosDX;
                DirectX::XMFLOAT3 baseFwdFable;
                const DirectX::XMFLOAT3* pBasePos = nullptr;
                const DirectX::XMFLOAT3* pBaseFwd = nullptr;
                if (camBaseThingIdx_ >= 0 && camBaseThingIdx_ < static_cast<int>(recs.size()) && camBaseThingIdx_ < static_cast<int>(things.size())) {
                    basePosDX = things[camBaseThingIdx_].worldPos;
                    baseFwdFable = recs[camBaseThingIdx_].fwdFable;
                    pBasePos = &basePosDX;
                    pBaseFwd = &baseFwdFable;
                }
                DirectX::XMFLOAT3 scriptedLookAtDX;
                const DirectX::XMFLOAT3* pLookAt = nullptr;
                if (camScriptedTargetIdx_ >= 0 && GetThingFocalPos(camScriptedTargetIdx_, renderer, scriptedLookAtDX)) {
                    pLookAt = &scriptedLookAtDX;
                }

                DirectX::XMFLOAT3 pos, fwd;
                float fov = 45.0f, roll = 0.0f;
                std::vector<std::string> triggeredEvents;
                if (ThingEditor::EvaluateCameraPointPose(
                        recs[activeCamThingIdx_], things[activeCamThingIdx_].worldPos,
                        camSplineTime_, pos, fwd, fov, roll, camSplineDuration_,
                        camStartNode_, camEndNode_, pBasePos, pBaseFwd, viewportAspect, camFovOverride_,
                        &triggeredEvents, prevT, pLookAt))
                {
                    for (const auto& ev : triggeredEvents) {
                        cameraMessages_.push_back(CutsceneLibrary::ToUpper(ev));
                    }
                    if (cameraOverride) {
                        ApplyShakeOffset(pos);
                        renderer.camPos = pos;
                        renderer.camYaw = std::atan2(fwd.x, fwd.z);
                        renderer.camPitch = std::asin(std::clamp(fwd.y, -0.998f, 0.998f));
                        renderer.camFovDeg = std::clamp(fov, 12.0f, 115.0f);
                        renderer.camRollRad = roll;
                    }
                }
            }
            if (waitForCamera_ && camSplineTime_ >= camSplineDuration_) {
                waitForCamera_ = false;
            }
        }
        else if (camRotateActive_) {
            camRotateElapsed_ += dt;
            float t = (camRotateDuration_ > 1e-4f) ? (camRotateElapsed_ / camRotateDuration_) : 0.0f;
            DirectX::XMFLOAT3 tp;
            if (GetThingWorldPos(camRotateTargetIdx_, renderer, tp) && cameraOverride) {
                float ang = t * 6.28318530718f;
                float c = std::cos(ang), s = std::sin(ang);
                DirectX::XMFLOAT3 eye = {
                    tp.x + camRotateOffsetDX_.x * c - camRotateOffsetDX_.z * s,
                    tp.y + camRotateOffsetDX_.y,
                    tp.z + camRotateOffsetDX_.x * s + camRotateOffsetDX_.z * c
                };
                ApplyShakeOffset(eye);
                DirectX::XMFLOAT3 tgt = { tp.x, tp.y + 1.4f, tp.z };
                DirectX::XMFLOAT3 fwd = { tgt.x - eye.x, tgt.y - eye.y, tgt.z - eye.z };
                float fl = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
                if (fl > 1e-4f) { fwd.x /= fl; fwd.y /= fl; fwd.z /= fl; }
                renderer.camPos = eye;
                renderer.camYaw = std::atan2(fwd.x, fwd.z);
                renderer.camPitch = std::asin(std::clamp(fwd.y, -0.998f, 0.998f));
                renderer.camRollRad = 0.0f;
            }
            if (camRotateElapsed_ >= camRotateDuration_ && waitForCamera_) waitForCamera_ = false;
        }
        else if (proceduralCamActive_) {
            if (procCamLerpDuration_ > 0.001f && procCamLerpElapsed_ < procCamLerpDuration_) {
                procCamLerpElapsed_ = (std::min)(procCamLerpDuration_, procCamLerpElapsed_ + dt);
            }
            float t = (procCamLerpDuration_ > 0.001f) ? std::clamp(procCamLerpElapsed_ / procCamLerpDuration_, 0.0f, 1.0f) : 1.0f;
            DirectX::XMFLOAT3 eye = {
                procCamStartPos_.x + (procCamEndPos_.x - procCamStartPos_.x) * t,
                procCamStartPos_.y + (procCamEndPos_.y - procCamStartPos_.y) * t,
                procCamStartPos_.z + (procCamEndPos_.z - procCamStartPos_.z) * t
            };
            DirectX::XMFLOAT3 tgt = {
                procCamStartTarget_.x + (procCamEndTarget_.x - procCamStartTarget_.x) * t,
                procCamStartTarget_.y + (procCamEndTarget_.y - procCamStartTarget_.y) * t,
                procCamStartTarget_.z + (procCamEndTarget_.z - procCamStartTarget_.z) * t
            };
            if (procCamTargetThingIdx_ >= 0) {
                GetThingFocalPos(procCamTargetThingIdx_, renderer, tgt);
            }
            if (cameraOverride) {
                ApplyShakeOffset(eye);
                DirectX::XMFLOAT3 fwd = { tgt.x - eye.x, tgt.y - eye.y, tgt.z - eye.z };
                float fl = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
                if (fl > 1e-4f) { fwd.x /= fl; fwd.y /= fl; fwd.z /= fl; }
                renderer.camPos = eye;
                renderer.camYaw = std::atan2(fwd.x, fwd.z);
                renderer.camPitch = std::asin(std::clamp(fwd.y, -0.998f, 0.998f));
                renderer.camFovDeg = std::clamp(procCamFov_, 12.0f, 115.0f);
                renderer.camRollRad = 0.0f;
            }
            if (waitForCamera_ && t >= 1.0f) waitForCamera_ = false;
        }
    }

    void ActivateCameraPoint(int cIdx, float fovOverrideDeg, int baseThingIdx, int startNode, int endNode, LandscapeRenderer& renderer) {
        activeCamThingIdx_ = cIdx;
        proceduralCamActive_ = false;
        camRotateActive_ = false;
        camSplineTime_ = 0.0f;
        camSplinePrevTime_ = -1.0f;
        camSplineDuration_ = 0.0f;
        camFovOverride_ = fovOverrideDeg;
        camBaseThingIdx_ = baseThingIdx;
        camStartNode_ = startNode;
        camEndNode_ = endNode;
        camScriptedTargetIdx_ = -1;
        cameraMessages_.clear();

        const auto& recs = renderer.GetObjects().GetTngRecords();
        if (cIdx >= 0 && cIdx < static_cast<int>(recs.size())) {
            activeCameraName = recs[cIdx].scriptName;
            if (const auto* sc = recs[cIdx].FindCtc("CTCCameraPointScripted")) {
                uint64_t tUid = tng_detail::ParseUidVal(sc->GetProp("ThingUID"));
                if (tUid != 0) camScriptedTargetIdx_ = FindThingByUID(tUid, renderer);
            }
        }
        UpdateCamera(0.0f, renderer);
    }

    // Executes one cutscene macro command; returns true if the command blocks macro advancement
    bool ExecuteCommand(
        const CutsceneCommand& cmd,
        LandscapeRenderer& renderer,
        TerrainAssets& assets,
        EnvironmentSystem& envSys,
        float& timeOfDay,
        int& envThemeIdx,
        bool instantMode)
    {
        const std::string& u = cmd.commandUpper;
        auto argS = [&](size_t i) -> std::string {
            return (i < cmd.args.size()) ? cmd.args[i] : std::string();
        };
        auto argF = [&](size_t i, float defVal) -> float {
            if (i >= cmd.args.size() || cmd.args[i].empty()) return defVal;
            try { return std::stof(cmd.args[i]); } catch (...) { return defVal; }
        };
        auto argI = [&](size_t i, int defVal) -> int {
            if (i >= cmd.args.size() || cmd.args[i].empty()) return defVal;
            try { return std::stoi(cmd.args[i]); } catch (...) { return defVal; }
        };
        auto stripQuotes = [](const std::string& s) -> std::string {
            std::string t = CutsceneLibrary::Trim(s);
            if (t.size() >= 2 && ((t.front() == '\'' && t.back() == '\'') || (t.front() == '"' && t.back() == '"'))) {
                return t.substr(1, t.size() - 2);
            }
            return t;
        };
        auto parseGroupMethod = [](const std::string& s) -> ETextGroupSelect {
            std::string up = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(s));
            if (up == "RANDOM") return ETextGroupSelect::Random;
            if (up == "NOREPEAT") return ETextGroupSelect::RandomNoRepeat;
            if (up == "SEQUENCE") return ETextGroupSelect::Sequential;
            return ETextGroupSelect::None;
        };
        auto stepOneScriptFrame = [&]() -> bool {
            if (instantMode || !scriptFrameProcess_) return false;
            waitTimer_ = 1.0f / 15.0f;
            return true;
        };

        // =========================================================================
        // GLOBAL COMMANDS (no actor prefix)
        // =========================================================================
        if (cmd.actor.empty()) {
            // --- TIMING & ENGINE CONTROL ---
            if (u == "GAMEPAUSE" || u == "DGAMEPAUSE") {
                if (instantMode) return false;
                float sec = argF(0, 0.5f);
                if (CutsceneLibrary::ToUpper(argS(1)) == "CLOCK") {
                    waitTimer_ = (std::max)(0.0f, sec);
                }
                else {
                    // Retail Fable: 1 initial frame + ceil(sec * 15) frames
                    waitTimer_ = (std::max)(1.0f / 15.0f, sec + (scriptFrameProcess_ ? (1.0f / 15.0f) : 0.0f));
                }
                return waitTimer_ > 0.0f;
            }
            if (u == "DOSCRIPTFRAME" || u == "DOSCRIPTFRAME1" || u == "DOONEFRAME") {
                if (instantMode || !scriptFrameProcess_) return false;
                int frames = (u == "DOSCRIPTFRAME1" || u == "DOONEFRAME") ? 1 : (std::max)(1, argI(0, 1));
                waitTimer_ = static_cast<float>(frames) / 15.0f;
                return true;
            }
            if (u == "SCRIPTFRAME") {
                scriptFrameProcess_ = !IsFalseArg(argS(0));
                return false;
            }
            if (u == "STARTTIMECODE") {
                timeCodeFrame_ = 0;
                timeCodeAccum_ = 0.0f;
                return false;
            }
            if (u == "CAMERAPAUSE") {
                cameraPauseFlag_ = !IsFalseArg(argS(0));
                return false;
            }
            if (u == "ANIMATIONPAUSE") {
                animPauseFlag_ = !IsFalseArg(argS(0));
                return false;
            }
            if (u == "DEBUGCAMERA") {
                debugCameraOverlay = !IsFalseArg(argS(0));
                return false;
            }
            if (u == "ENABLEBLACKSCREENSUBTITLES") {
                displaySubtitlesOverFades = true;
                return false;
            }
            if (u == "STAYFADEDOUT") {
                // Retail Fable (dene_scripting_tools.cpp:4563): prevents auto-fade-in on Skip
                fadeInOnSkip_ = false;
                return false;
            }
            if (u == "FADEOUT") {
                // FadeOut fadeOutSecs, fadeInSecs, [color=black], [override]
                bool isFadingOut = (fadeTargetAlpha >= 0.99f && (fadeElapsed < fadeDuration || fadeLocked));
                if (!isFadingOut || CutsceneLibrary::ToUpper(argS(3)) == "OVERRIDE") {
                    float fOut = (std::max)(0.01f, argF(0, 0.5f));
                    float fIn  = (std::max)(0.01f, argF(1, 0.5f));
                    fadeStartAlpha = fadeAlpha;
                    fadeTargetAlpha = 1.0f;
                    fadeDuration = fOut;
                    fadeOutHoldInDuration = fIn;
                    fadeElapsed = 0.0f;
                    std::string cUp = CutsceneLibrary::ToUpper(argS(2));
                    if (cUp.empty() || cUp == "BLACK") {
                        fadeColor = { 0.0f, 0.0f, 0.0f };
                        fadeLocked = true;
                        fadeAutoReturn = false;
                    }
                    else {
                        if (cUp == "WHITE") fadeColor = { 1.0f, 1.0f, 1.0f };
                        else if (cUp == "RED") fadeColor = { 1.0f, 0.0f, 0.0f };
                        else if (cUp == "FIRE") fadeColor = { 152.0f / 255.0f, 79.0f / 255.0f, 0.0f };
                        else fadeColor = { 0.0f, 0.0f, 0.0f };
                        fadeLocked = false;
                        fadeAutoReturn = true;
                    }
                }
                return false;
            }
            if (u == "FADEIN") {
                fadeLocked = false;
                fadeAutoReturn = false;
                fadeStartAlpha = fadeAlpha;
                fadeTargetAlpha = 0.0f;
                fadeDuration = (std::max)(0.01f, argF(0, fadeOutHoldInDuration));
                fadeElapsed = 0.0f;
                return false;
            }
            if (u == "FULLSCREEN") {
                letterboxActive = false;
                return false;
            }
            if (u == "TINTSCREENTO" && cmd.args.size() >= 6) {
                // TintScreenTo duration, alpha, sat, contrast, brightness, 'r,g,b', [bypassList]
                float dur = (std::max)(0.0f, argF(0, 0.5f));
                ScreenColourFilterSettings target;
                target.alpha = std::clamp(argF(1, 0.5f), 0.0f, 1.0f);
                target.saturation = std::clamp(argF(2, 1.0f), 0.0f, 1.0f);
                target.contrast = std::clamp(argF(3, 0.0f), -1.0f, 1.0f);
                target.brightness = std::clamp(argF(4, 0.0f), -0.5f, 0.5f);
                std::string rgbStr = stripQuotes(argS(5));
                if (!rgbStr.empty() && rgbStr.front() == '(') rgbStr.erase(rgbStr.begin());
                if (!rgbStr.empty() && rgbStr.back() == ')') rgbStr.pop_back();
                float r = 255.0f, g = 255.0f, b = 255.0f;
                if (sscanf_s(rgbStr.c_str(), " %f , %f , %f", &r, &g, &b) == 3) {
                    target.tint[0] = std::clamp(r / 255.0f, 0.0f, 1.0f);
                    target.tint[1] = std::clamp(g / 255.0f, 0.0f, 1.0f);
                    target.tint[2] = std::clamp(b / 255.0f, 0.0f, 1.0f);
                }
                if (instantMode || dur <= 0.001f) {
                    renderer.screenColourFilter = target;
                    filterAnimating = false;
                }
                else {
                    filterStart = renderer.screenColourFilter;
                    if (filterStart.alpha <= 0.001f) {
                        filterStart.saturation = 1.0f;
                        filterStart.contrast = 0.0f;
                        filterStart.brightness = 0.0f;
                        filterStart.tint[0] = target.tint[0];
                        filterStart.tint[1] = target.tint[1];
                        filterStart.tint[2] = target.tint[2];
                    }
                    filterTarget = target;
                    filterElapsed = 0.0f;
                    filterDuration = dur;
                    filterAnimating = true;
                }
                return false;
            }
            if (u == "TINTSCREENOUT") {
                float dur = (std::max)(0.0f, argF(0, 0.5f));
                ScreenColourFilterSettings target = renderer.screenColourFilter;
                target.alpha = 0.0f;
                target.saturation = 1.0f;
                target.contrast = 0.0f;
                target.brightness = 0.0f;
                if (instantMode || dur <= 0.001f) {
                    renderer.screenColourFilter = ScreenColourFilterSettings{};
                    filterAnimating = false;
                }
                else {
                    filterStart = renderer.screenColourFilter;
                    filterTarget = target;
                    filterElapsed = 0.0f;
                    filterDuration = dur;
                    filterAnimating = true;
                }
                return false;
            }

            // --- CAMERAS ---
            if (u == "USECAMERA") {
                // UseCamera camName, [fov=-1], [baseThing=NULL], [startNode=0], [endNode=-1]
                if (!cmd.args.empty() && !IsNullArg(cmd.args[0])) {
                    int cIdx = FindThingByName(cmd.args[0], renderer);
                    if (cIdx >= 0) {
                        float fov = (cmd.args.size() >= 2 && !cmd.args[1].empty()) ? argF(1, -1.0f) : -1.0f;
                        int baseIdx = (cmd.args.size() >= 3 && !IsNullArg(cmd.args[2])) ? FindThingByName(cmd.args[2], renderer) : -1;
                        int sNode = (cmd.args.size() >= 4) ? argI(3, 0) : 0;
                        int eNode = (cmd.args.size() >= 5) ? argI(4, -1) : -1;
                        ActivateCameraPoint(cIdx, fov, baseIdx, sNode, eNode, renderer);
                        if (cameraPauseFlag_) return stepOneScriptFrame();
                    }
                }
                return false;
            }
            if (u == "NOLOADUSECAMERA") {
                // NoLoadUseCamera camName, [startNode=0], [endNode=-1]
                if (!cmd.args.empty() && !IsNullArg(cmd.args[0])) {
                    int cIdx = FindThingByName(cmd.args[0], renderer);
                    if (cIdx >= 0) {
                        int sNode = (cmd.args.size() >= 2) ? argI(1, 0) : 0;
                        int eNode = (cmd.args.size() >= 3) ? argI(2, -1) : -1;
                        ActivateCameraPoint(cIdx, -1.0f, -1, sNode, eNode, renderer);
                        if (cameraPauseFlag_) return stepOneScriptFrame();
                    }
                }
                return false;
            }
            if (u == "RESETCAMERA") {
                activeCamThingIdx_ = -1;
                proceduralCamActive_ = false;
                camRotateActive_ = false;
                camFovOverride_ = -1.0f;
                activeCameraName.clear();
                return false;
            }
            if (u == "WAITFORCAMERA") {
                if (instantMode) return false;
                bool splineRunning = (activeCamThingIdx_ >= 0 && camSplineDuration_ > camSplineTime_ + 0.02f);
                bool procRunning = (proceduralCamActive_ && procCamLerpDuration_ > procCamLerpElapsed_ + 0.02f);
                bool rotRunning = (camRotateActive_ && camRotateDuration_ > camRotateElapsed_ + 0.02f);
                if (splineRunning || procRunning || rotRunning) {
                    waitForCamera_ = true;
                    return true;
                }
                return false;
            }
            if (u == "WAITFORMESSAGECAMERA") {
                if (instantMode || cmd.args.empty()) return false;
                std::string wantMsg = CutsceneLibrary::ToUpper(CutsceneLibrary::Trim(cmd.args[0]));
                auto mit = std::find(cameraMessages_.begin(), cameraMessages_.end(), wantMsg);
                if (mit != cameraMessages_.end()) {
                    cameraMessages_.erase(mit);
                    return false;
                }
                bool camStillRunning = (activeCamThingIdx_ >= 0 && camSplineDuration_ > 0.01f && camSplineTime_ < camSplineDuration_);
                if (camStillRunning) {
                    waitForCameraMsg_ = wantMsg;
                    return true;
                }
                return false;
            }
            if (u == "CAMERALOOKAT") {
                int posIdx = FindThingByName(argS(0), renderer);
                int tgtIdx = FindThingByName(argS(1), renderer);
                DirectX::XMFLOAT3 pp, tp;
                if (GetThingWorldPos(posIdx, renderer, pp) && GetThingFocalPos(tgtIdx, renderer, tp)) {
                    // Fable C3DVector(v1, v2, v3) -> DX (v1, v3, v2)
                    DirectX::XMFLOAT3 eye = { pp.x + argF(3, 0.0f), pp.y + argF(5, 0.0f), pp.z + argF(4, 0.0f) };
                    activeCamThingIdx_ = -1;
                    camRotateActive_ = false;
                    proceduralCamActive_ = true;
                    procCamStartPos_ = eye;
                    procCamEndPos_ = eye;
                    procCamStartTarget_ = tp;
                    procCamEndTarget_ = tp;
                    procCamTargetThingIdx_ = tgtIdx;
                    procCamLerpElapsed_ = 0.0f;
                    procCamLerpDuration_ = (std::max)(0.0f, argF(2, 0.0f));
                    procCamFov_ = ThingEditor::FableHorizFovToDXVertFov(72.0f, viewportAspect);
                    activeCameraName = argS(0);
                    UpdateCamera(0.0f, renderer);
                    return stepOneScriptFrame();
                }
                return false;
            }
            if (u == "CAMERALOOKBETWEEN") {
                int p1Idx = FindThingByName(argS(0), renderer);
                int p2Idx = FindThingByName(argS(1), renderer);
                int tgtIdx = FindThingByName(argS(2), renderer);
                DirectX::XMFLOAT3 p1, p2, tp;
                if (GetThingWorldPos(p1Idx, renderer, p1) && GetThingWorldPos(p2Idx, renderer, p2) && GetThingFocalPos(tgtIdx, renderer, tp)) {
                    float dur = (std::max)(0.0f, argF(3, 1.0f));
                    activeCamThingIdx_ = -1;
                    camRotateActive_ = false;
                    proceduralCamActive_ = true;
                    procCamStartPos_ = { p1.x + argF(4, 0.0f), p1.y + argF(6, 0.0f), p1.z + argF(5, 0.0f) };
                    procCamEndPos_   = { p2.x + argF(7, 0.0f), p2.y + argF(9, 0.0f), p2.z + argF(8, 0.0f) };
                    procCamStartTarget_ = tp;
                    procCamEndTarget_ = tp;
                    procCamTargetThingIdx_ = tgtIdx;
                    procCamLerpElapsed_ = 0.0f;
                    procCamLerpDuration_ = dur;
                    procCamFov_ = ThingEditor::FableHorizFovToDXVertFov(72.0f, viewportAspect);
                    activeCameraName = argS(0);
                    UpdateCamera(0.0f, renderer);
                    return stepOneScriptFrame();
                }
                return false;
            }
            if (u == "CAMERAFOVLOOKBETWEEN" || u == "CAMERAFOVLOOKBETWEENPOS") {
                // CameraFOVLookBetween pos1, pos2, target, time, [fovDeg]
                // CameraFOVLookBetweenPos pos1, pos2, target, time, [fovDeg/v1], [v2], [v3]
                int p1Idx = FindThingByName(argS(0), renderer);
                int p2Idx = FindThingByName(argS(1), renderer);
                int tgtIdx = FindThingByName(argS(2), renderer);
                DirectX::XMFLOAT3 p1, p2, tp;
                if (GetThingWorldPos(p1Idx, renderer, p1) && GetThingWorldPos(p2Idx, renderer, p2) && GetThingWorldPos(tgtIdx, renderer, tp)) {
                    float dur = (std::max)(0.0f, argF(3, 1.0f));
                    float hFov = (cmd.args.size() >= 5 && !cmd.args[4].empty()) ? argF(4, 72.0f) : 72.0f;
                    if (hFov <= 1.0f && hFov > 0.01f) hFov *= 360.0f;
                    if (hFov < 5.0f || hFov > 160.0f) hFov = 72.0f;
                    activeCamThingIdx_ = -1;
                    camRotateActive_ = false;
                    proceduralCamActive_ = true;
                    procCamStartPos_ = p1;
                    procCamEndPos_ = p2;
                    if (u == "CAMERAFOVLOOKBETWEENPOS") {
                        DirectX::XMFLOAT3 offTgt = { tp.x + argF(4, 0.0f), tp.y + argF(6, 0.0f), tp.z + argF(5, 0.0f) };
                        procCamStartTarget_ = offTgt;
                        procCamEndTarget_ = offTgt;
                        procCamTargetThingIdx_ = -1;
                    }
                    else {
                        DirectX::XMFLOAT3 fp = tp;
                        GetThingFocalPos(tgtIdx, renderer, fp);
                        procCamStartTarget_ = fp;
                        procCamEndTarget_ = fp;
                        procCamTargetThingIdx_ = tgtIdx;
                    }
                    procCamLerpElapsed_ = 0.0f;
                    procCamLerpDuration_ = dur;
                    procCamFov_ = ThingEditor::FableHorizFovToDXVertFov(hFov, viewportAspect);
                    activeCameraName = argS(0);
                    UpdateCamera(0.0f, renderer);
                    return stepOneScriptFrame();
                }
                return false;
            }
            if (u == "CAMERAPATH") {
                DirectX::XMFLOAT3 sc, sf, ec, ef;
                if (GetThingWorldPos(FindThingByName(argS(0), renderer), renderer, sc) &&
                    GetThingWorldPos(FindThingByName(argS(1), renderer), renderer, sf) &&
                    GetThingWorldPos(FindThingByName(argS(2), renderer), renderer, ec) &&
                    GetThingWorldPos(FindThingByName(argS(3), renderer), renderer, ef))
                {
                    activeCamThingIdx_ = -1;
                    camRotateActive_ = false;
                    proceduralCamActive_ = true;
                    procCamStartPos_ = sc;
                    procCamEndPos_ = ec;
                    procCamStartTarget_ = sf;
                    procCamEndTarget_ = ef;
                    procCamTargetThingIdx_ = -1;
                    procCamLerpElapsed_ = 0.0f;
                    procCamLerpDuration_ = (std::max)(0.05f, argF(4, 2.0f));
                    procCamFov_ = ThingEditor::FableHorizFovToDXVertFov(72.0f, viewportAspect);
                    activeCameraName = argS(0);
                    UpdateCamera(0.0f, renderer);
                }
                return false;
            }
            if (u == "CAMERAROTATETHING" && cmd.args.size() >= 5) {
                int tIdx = FindThingByName(argS(0), renderer);
                if (tIdx >= 0) {
                    activeCamThingIdx_ = -1;
                    proceduralCamActive_ = false;
                    camRotateActive_ = true;
                    camRotateTargetIdx_ = tIdx;
                    camRotateDuration_ = (std::max)(0.1f, argF(1, 2.0f));
                    camRotateElapsed_ = 0.0f;
                    // Fable offset (v1, v2, v3_up) -> DX (v1, v3_up, v2)
                    camRotateOffsetDX_ = { argF(2, 0.0f), argF(4, 1.5f), argF(3, 3.0f) };
                    activeCameraName = "Orbit:" + argS(0);
                    UpdateCamera(0.0f, renderer);
                    return stepOneScriptFrame();
                }
                return false;
            }
            if (u == "CAMERARIG" && cmd.args.size() >= 6) {
                int camIdx = FindThingByName(argS(0), renderer);
                int rigIdx = FindThingByName(argS(1), renderer);
                if (camIdx >= 0 && rigIdx >= 0) {
                    DirectX::XMFLOAT3 offDX = { argF(2, 0.0f), argF(4, 0.0f), argF(3, 0.0f) };
                    float dur = (std::max)(0.05f, argF(5, 1.0f));
                    if (instantMode) {
                        DirectX::XMFLOAT3 tp;
                        if (GetThingWorldPos(rigIdx, renderer, tp)) {
                            SetThingWorldPos(camIdx, renderer, { tp.x + offDX.x, tp.y + offDX.y, tp.z + offDX.z });
                            ActivateCameraPoint(camIdx, -1.0f, -1, 0, -1, renderer);
                        }
                    }
                    else {
                        activeCamRigTask_.active = true;
                        activeCamRigTask_.camIdx = camIdx;
                        activeCamRigTask_.rigTargetIdx = rigIdx;
                        activeCamRigTask_.offsetDX = offDX;
                        activeCamRigTask_.elapsed = 0.0f;
                        activeCamRigTask_.duration = dur;
                        return true;
                    }
                }
                return false;
            }
            if (u == "USECAMERAFOVMARKERLIST" && cmd.args.size() >= 7) {
                // Exact GetBestThingFromMarkerList (dene_scripting_tools.cpp:625-658 & 3086-3121)
                int heroIdx = FindThingByName(argS(0), renderer);
                int jobIdx  = FindThingByName(argS(1), renderer);
                DirectX::XMFLOAT3 pHero, pJob;
                if (GetThingWorldPos(heroIdx, renderer, pHero) && GetThingWorldPos(jobIdx, renderer, pJob)) {
                    float lx = pHero.x - pJob.x, lz = pHero.z - pJob.z;
                    float ll = std::sqrt(lx * lx + lz * lz);
                    if (ll > 1e-4f) { lx /= ll; lz /= ll; }
                    bool pickBest = !IsFalseArg(argS(8));
                    float bestDot = pickBest ? -2.0f : 2.0f;
                    int chosenIdx = -1;
                    for (int k = 2; k <= 5; ++k) {
                        int mIdx = FindThingByName(argS(k), renderer);
                        DirectX::XMFLOAT3 pm;
                        if (GetThingWorldPos(mIdx, renderer, pm)) {
                            float tx = pm.x - pJob.x, tz = pm.z - pJob.z;
                            float tl = std::sqrt(tx * tx + tz * tz);
                            if (tl > 1e-4f) { tx /= tl; tz /= tl; }
                            float dot = tx * lx + tz * lz;
                            if ((pickBest && dot > bestDot) || (!pickBest && dot < bestDot)) {
                                bestDot = dot;
                                chosenIdx = mIdx;
                            }
                        }
                    }
                    if (chosenIdx >= 0) {
                        float dur = (std::max)(0.05f, argF(6, 1.0f));
                        float fovDeg = (cmd.args.size() >= 8 && !cmd.args[7].empty()) ? argF(7, 72.0f) : 72.0f;
                        if (cmd.args.size() >= 10 && !cmd.args[9].empty()) {
                            ActivateCameraPoint(chosenIdx, fovDeg, -1, 0, -1, renderer);
                        }
                        else {
                            DirectX::XMFLOAT3 mp, jp;
                            GetThingWorldPos(chosenIdx, renderer, mp);
                            GetThingFocalPos(jobIdx, renderer, jp);
                            activeCamThingIdx_ = -1;
                            camRotateActive_ = false;
                            proceduralCamActive_ = true;
                            procCamStartPos_ = mp;
                            procCamEndPos_ = mp;
                            procCamStartTarget_ = jp;
                            procCamEndTarget_ = jp;
                            procCamTargetThingIdx_ = jobIdx;
                            procCamLerpElapsed_ = 0.0f;
                            procCamLerpDuration_ = dur;
                            procCamFov_ = ThingEditor::FableHorizFovToDXVertFov(fovDeg, viewportAspect);
                            UpdateCamera(0.0f, renderer);
                        }
                    }
                }
                return false;
            }
            if (u == "CAMERASHAKE" && cmd.args.size() >= 2) {
                // Retail Fable (dene_scripting_tools.cpp:4671): args[0] = duration, args[1] = intensity!
                float dur = std::clamp(argF(0, 0.5f), 0.05f, 30.0f);
                float intensity = std::clamp(argF(1, 0.25f), 0.02f, 2.0f);
                shakeTotalDuration = dur;
                shakeTimer = dur;
                shakeStrength = intensity;
                return false;
            }

            // --- DIALOG / UI PROMPTS ---
            if (u == "WAITACTIVEDIALOG") {
                if (!instantMode && (subtitleTimer > 0.01f || !conversationQueue_.empty())) {
                    waitForDialog_ = true;
                    return true;
                }
                return false;
            }
            if (u == "PRINT" && !cmd.args.empty()) {
                std::string raw = stripQuotes(cmd.args[0]);
                std::string spk, txt;
                screenTitleText = (textBank_.ResolveTag(assets.GetGameRoot(), raw, spk, txt) && !txt.empty()) ? txt : raw;
                screenTitleTimer = (std::max)(0.5f, argF(1, 5.0f));
                return false;
            }
            if (u == "GAMEINFO" && !cmd.args.empty()) {
                if (instantMode) return false;
                std::string raw = stripQuotes(cmd.args[0]);
                std::string spk, txt;
                pendingGameInfo.text = (textBank_.ResolveTag(assets.GetGameRoot(), raw, spk, txt) && !txt.empty()) ? txt : raw;
                pendingGameInfo.active = true;
                return true;
            }
            if (u == "ASKQUESTION" && !cmd.args.empty() && !answeredQuestion_) {
                if (instantMode) return false;
                conversationQueue_.clear();
                conversationActive_ = false;
                activeSubtitle.clear();
                subtitleTimer = 0.0f;
                auto resolveOr = [&](const std::string& tag, const std::string& fallback) -> std::string {
                    if (tag.empty()) return fallback;
                    std::string spk, txt;
                    if (textBank_.ResolveTag(assets.GetGameRoot(), tag, spk, txt) && !txt.empty()) return txt;
                    return tag;
                };
                pendingQuestion.questionText = resolveOr(stripQuotes(argS(0)), stripQuotes(argS(0)));
                pendingQuestion.reply0Text   = resolveOr(stripQuotes(argS(1).empty() ? "TEXT_OBJECT_HERO_ANSWER_YES" : argS(1)), "Yes");
                pendingQuestion.reply1Text   = resolveOr(stripQuotes(argS(2).empty() ? "TEXT_OBJECT_HERO_ANSWER_NO"  : argS(2)), "No");
                pendingQuestion.active = true;
                return true;
            }

            // --- TIME, ENVIRONMENT, LIGHTS ---
            if (u == "SETTIME" && !cmd.args.empty()) {
                float targetH = std::fmod((std::max)(0.0f, argF(0, timeOfDay)), 24.0f);
                float dur = (std::max)(0.0f, argF(2, 0.0f));
                if (instantMode || dur <= 0.01f) {
                    timeOfDay = targetH;
                    timeFastForwardActive_ = false;
                }
                else {
                    timeFFStart_ = timeOfDay;
                    float diff = targetH - timeOfDay;
                    if (diff < 0.0f) diff += 24.0f;
                    timeFFDelta_ = diff;
                    timeFFElapsed_ = 0.0f;
                    timeFFDuration_ = dur;
                    timeFastForwardActive_ = true;
                }
                return false;
            }
            if (u == "USETHEME" && !cmd.args.empty() && !IsNullArg(cmd.args[0])) {
                float dur = (std::max)(0.0f, argF(1, 0.0f));
                if (instantMode) dur = 0.0f;
                if (CutsceneLibrary::ToUpper(cmd.args[0]) == "RESET") {
                    envThemeIdx = savedEnvThemeIdx;
                    themeOverrideActive = false;
                    themeTransitionTime = dur;
                    hasPendingThemeTransition = true;
                }
                else {
                    // Use exact lookup so unresolved $THEME variables or typos don't clobber theme to index 0
                    int idx = envSys.FindThemeIndexExact(cmd.args[0]);
                    if (idx >= 0) {
                        envThemeIdx = idx;
                        themeOverrideActive = true;
                        themeTransitionTime = dur;
                        hasPendingThemeTransition = true;
                    }
                }
                return false;
            }
            if (u == "SETLIGHTSCENE" && !cmd.args.empty()) {
                int sceneIdx = argI(0, -1);
                if (sceneIdx >= 0 && sceneIdx < static_cast<int>(activeEntry_.lightScenes.size())) {
                    // Turn off all cutscene lights first (matches dene_scripting_tools.cpp:4685-4696)
                    for (const auto& ld : activeEntry_.lights) {
                        int lIdx = FindThingByName(ld.name, renderer);
                        if (lIdx >= 0) renderer.GetObjects().SetThingLightColour(lIdx, 0.0f, 0.0f, 0.0f);
                    }
                    // Turn on lights listed in LightScene[sceneIdx]
                    for (int li : activeEntry_.lightScenes[static_cast<size_t>(sceneIdx)]) {
                        if (li >= 0 && li < static_cast<int>(activeEntry_.lights.size())) {
                            const auto& ld = activeEntry_.lights[static_cast<size_t>(li)];
                            int lIdx = FindThingByName(ld.name, renderer);
                            if (lIdx >= 0) renderer.GetObjects().SetThingLightColour(lIdx, ld.r, ld.g, ld.b);
                        }
                    }
                    return stepOneScriptFrame();
                }
                return false;
            }
            if (u == "CREATELIGHT" && cmd.args.size() >= 8) {
                int pIdx = FindThingByName(argS(0), renderer);
                DirectX::XMFLOAT3 lp;
                if (GetThingWorldPos(pIdx, renderer, lp)) {
                    int lIdx = SpawnTempLight(renderer, lp, argF(1, 255.0f), argF(2, 255.0f), argF(3, 255.0f),
                                              argF(4, 1.0f), argF(5, 8.0f), argF(6, 0.0f), argS(7));
                    if (lIdx >= 0 && !argS(7).empty()) {
                        actorBindings_[CutsceneLibrary::ToUpper(argS(7))] = lIdx;
                    }
                }
                return false;
            }

            // --- FLAGS ---
            if (u == "SETFLAG" && cmd.args.size() >= 2) {
                flags_[CutsceneLibrary::ToUpper(cmd.args[0])] = !IsFalseArg(cmd.args[1]);
                return stepOneScriptFrame();
            }
            if (u == "WAITFLAG" && cmd.args.size() >= 2) {
                if (instantMode) return false;
                std::string fKey = CutsceneLibrary::ToUpper(cmd.args[0]);
                bool want = IsTrueArg(cmd.args[1]);
                bool cur = flags_.count(fKey) ? flags_[fKey] : false;
                if (cur != want) {
                    waitingFlagName = fKey;
                    waitingFlagExpected = want;
                    return true;
                }
                return false;
            }

            // --- ACTOR REGISTRATION / SPAWNING / REMOVAL ---
            if (u == "REGISTERACTOR" && !cmd.args.empty()) {
                std::string uName = CutsceneLibrary::ToUpper(cmd.args[0]);
                registeredActors_.insert(uName);
                int idx = FindThingByName(uName, renderer);
                if (idx >= 0) actorBindings_[uName] = idx;
                return false;
            }
            if (u == "GET" || u == "SCRIPTENTITY") {
                if (!cmd.args.empty()) {
                    int idx = FindThingByName(cmd.args[0], renderer);
                    if (idx >= 0) {
                        std::string alias = (cmd.args.size() >= 2 && !cmd.args[1].empty())
                            ? CutsceneLibrary::ToUpper(cmd.args[1])
                            : CutsceneLibrary::ToUpper(cmd.args[0]);
                        actorBindings_[alias] = idx;
                        GetOrInitActorState(alias, idx, renderer, assets);
                    }
                }
                return false;
            }
            if (u == "FALLBACKACQUIRE" && cmd.args.size() >= 2) {
                std::string alias = CutsceneLibrary::ToUpper(cmd.args[0]);
                const auto& recs = renderer.GetObjects().GetTngRecords();
                for (size_t ai = 1; ai < cmd.args.size(); ++ai) {
                    std::string wantDef = CutsceneLibrary::ToUpper(cmd.args[ai]);
                    bool found = false;
                    for (int i = 0; i < static_cast<int>(recs.size()); ++i) {
                        if (CutsceneLibrary::ToUpper(recs[i].defType) == wantDef) {
                            actorBindings_[alias] = i;
                            GetOrInitActorState(alias, i, renderer, assets);
                            found = true;
                            break;
                        }
                    }
                    if (found) break;
                }
                return false;
            }
            if (u == "CREATE" || u == "CREATENEAR" || u == "OBJECTCREATE") {
                if (cmd.args.size() >= 2) {
                    std::string defName = cmd.args[0];
                    std::string alias = (cmd.args.size() >= 3 && !cmd.args[2].empty()) ? cmd.args[2] : defName;
                    // Retail Fable (dene_scripting_tools.cpp:3591): Create args[5]==TRUE skips if alias already in entitymap
                    if (u == "CREATE" && IsTrueArg(argS(5)) && actorBindings_.count(CutsceneLibrary::ToUpper(alias))) {
                        return false;
                    }
                    int mIdx = FindThingByName(cmd.args[1], renderer);
                    DirectX::XMFLOAT3 sp = renderer.camPos;
                    const DirectX::XMFLOAT3* optFwd = nullptr;
                    if (mIdx >= 0) {
                        GetThingWorldPos(mIdx, renderer, sp);
                        if (u == "CREATENEAR" && cmd.args.size() >= 4) {
                            DirectX::XMFLOAT3 mf;
                            if (GetThingForwardDX(mIdx, renderer, mf)) {
                                float d = argF(3, 1.5f);
                                sp.x += mf.x * d;
                                sp.z += mf.z * d;
                                float gh = sp.y;
                                if (renderer.SampleTerrainHeight(sp.x, sp.z, gh)) sp.y = gh;
                            }
                        }
                        const auto& recs = renderer.GetObjects().GetTngRecords();
                        if (mIdx < static_cast<int>(recs.size())) optFwd = &recs[mIdx].fwdFable;
                    }
                    else {
                        float gh = sp.y;
                        if (renderer.SampleTerrainHeight(sp.x, sp.z, gh)) sp.y = gh;
                    }
                    std::string sname = (u == "CREATE" && cmd.args.size() >= 5 && !cmd.args[4].empty()) ? cmd.args[4] : alias;
                    int newIdx = SpawnTempActor(renderer, assets, defName, sp, sname, optFwd);
                    if (newIdx >= 0) {
                        std::string aliasUp = CutsceneLibrary::ToUpper(alias);
                        std::string snameUp = CutsceneLibrary::ToUpper(sname);
                        actorBindings_[aliasUp] = newIdx;
                        actorBindings_[snameUp] = newIdx;
                        if (u != "OBJECTCREATE") GetOrInitActorState(aliasUp, newIdx, renderer, assets);
                    }
                }
                return false;
            }
            if (u == "REMOVE" || u == "REMOVETHING") {
                if (!cmd.args.empty()) {
                    int idx = FindThingByName(cmd.args[0], renderer);
                    if (idx >= 0) renderer.GetObjects().SetThingHidden(idx, true);
                }
                return false;
            }
            if (u == "REMOVEALLTHINGS" && !cmd.args.empty()) {
                std::vector<int> list;
                FindAllThingsByScriptName(cmd.args[0], renderer, list);
                for (int idx : list) renderer.GetObjects().SetThingHidden(idx, true);
                return false;
            }
            if (u == "REMOVEALL") {
                // Retail Fable (dene_scripting_tools.cpp:2449): hides/shows all creatures excluding Hero
                bool show = IsFalseArg(argS(0));
                int heroIdx = FindThingByName("HERO", renderer);
                const auto& recs = renderer.GetObjects().GetTngRecords();
                const auto& things = renderer.GetObjects().GetThings();
                for (int i = 0; i < static_cast<int>(recs.size()) && i < static_cast<int>(things.size()); ++i) {
                    if (i != heroIdx && things[i].isCreature) {
                        renderer.GetObjects().SetThingHidden(i, !show);
                    }
                }
                return false;
            }
            if (u == "REMOVEEXTRAS" || u == "REMOVEEXTRA") {
                // Retail Fable (dene_scripting_tools.cpp:2498-2591)
                bool restore = IsFalseArg(argS(0));
                std::string modeUp = CutsceneLibrary::ToUpper(argS(1));
                bool isLimbo = (modeUp == "LIMBO");
                bool isReturn = (modeUp == "RETURN");
                int markerIdx = (!modeUp.empty() && !IsNullArg(modeUp) && !isLimbo && !isReturn) ? FindThingByName(argS(1), renderer) : -1;
                DirectX::XMFLOAT3 markerPos = {};
                bool hasMarker = (markerIdx >= 0 && GetThingWorldPos(markerIdx, renderer, markerPos));

                if (!extrasProcessed_) {
                    int heroIdx = FindThingByName("HERO", renderer);
                    std::unordered_set<int> keepIndices;
                    if (heroIdx >= 0) keepIndices.insert(heroIdx);
                    for (const auto& kv : actorStates_) keepIndices.insert(kv.second.thingIdx);
                    for (const auto& rn : registeredActors_) {
                        int rIdx = FindThingByName(rn, renderer);
                        if (rIdx >= 0) keepIndices.insert(rIdx);
                    }

                    bool hasArea = (!argS(2).empty() && !argS(3).empty());
                    DirectX::XMFLOAT3 areaCenter = {};
                    float areaRange = argF(3, 100.0f);
                    if (hasArea) GetThingWorldPos(FindThingByName(argS(2), renderer), renderer, areaCenter);

                    const auto& recs = renderer.GetObjects().GetTngRecords();
                    const auto& things = renderer.GetObjects().GetThings();
                    for (int i = 0; i < static_cast<int>(recs.size()) && i < static_cast<int>(things.size()); ++i) {
                        if (!things[i].isCreature) continue;
                        if (keepIndices.count(i)) continue;
                        std::string defUp = CutsceneLibrary::ToUpper(recs[i].defType);
                        if (defUp == "CREATURE_DEMON_DOOR_FACE_01" || defUp == "CREATURE_NW_DEMON_DOOR_FACE_01") continue;
                        if (registeredActors_.count(CutsceneLibrary::ToUpper(recs[i].scriptName))) continue;
                        if (hasArea) {
                            float dx = things[i].worldPos.x - areaCenter.x;
                            float dz = things[i].worldPos.z - areaCenter.z;
                            if (dx * dx + dz * dz > areaRange * areaRange) continue;
                        }
                        extrasSaved_.push_back({ i, things[i].worldPos, recs[i].fwdFable });
                        renderer.GetObjects().SetThingHidden(i, !restore);
                        if (!restore && hasMarker) {
                            SetThingWorldPos(i, renderer, markerPos);
                            CopyThingOrientation(i, markerIdx, renderer);
                        }
                    }
                    extrasProcessed_ = true;
                }
                else {
                    for (const auto& ex : extrasSaved_) {
                        renderer.GetObjects().SetThingHidden(ex.thingIdx, !restore);
                        if (restore && isReturn) {
                            SetThingWorldPos(ex.thingIdx, renderer, ex.posDX);
                            SaveStateIfNeeded(ex.thingIdx, renderer);
                            renderer.GetObjects().GetTngRecords()[ex.thingIdx].fwdFable = ex.fwdFable;
                            renderer.GetObjects().SyncThingFromRecord(ex.thingIdx);
                        }
                        else if (!restore && hasMarker) {
                            SetThingWorldPos(ex.thingIdx, renderer, markerPos);
                            CopyThingOrientation(ex.thingIdx, markerIdx, renderer);
                        }
                    }
                }
                return false;
            }
            if (u == "DRAWTHING" && cmd.args.size() >= 2) {
                int idx = FindThingByName(cmd.args[0], renderer);
                if (idx >= 0) renderer.GetObjects().SetThingHidden(idx, IsFalseArg(cmd.args[1]));
                return false;
            }
            if (u == "FADETHINGOUT" && cmd.args.size() >= 2) {
                int idx = FindThingByName(cmd.args[0], renderer);
                if (idx >= 0) {
                    float dur = argF(1, 0.5f);
                    float sA = argF(2, 1.0f);
                    float eA = argF(3, 0.0f);
                    if (instantMode || dur <= 0.01f) {
                        renderer.GetObjects().SetThingHidden(idx, eA <= 0.005f);
                        renderer.GetObjects().SetThingAlpha(idx, eA);
                    }
                    else {
                        activeFadeTask_ = { true, idx, -1, false, sA, eA, 0.0f, dur };
                        return true;
                    }
                }
                return false;
            }
            if (u == "FADETHINGIN" && !cmd.args.empty()) {
                int idx = FindThingByName(cmd.args[0], renderer);
                if (idx >= 0) {
                    float dur = argF(1, 0.0f);
                    float sA = argF(2, 0.0f);
                    float eA = argF(3, 1.0f);
                    renderer.GetObjects().SetThingHidden(idx, false);
                    if (instantMode || dur <= 0.01f) {
                        renderer.GetObjects().SetThingAlpha(idx, eA);
                    }
                    else {
                        activeFadeTask_ = { true, idx, -1, false, sA, eA, 0.0f, dur };
                        return true;
                    }
                }
                return false;
            }
            if (u == "COLLIDE" && !cmd.args.empty()) {
                int idx = FindThingByName(cmd.args[0], renderer);
                if (idx >= 0) {
                    auto& st = GetOrInitActorState(CutsceneLibrary::ToUpper(cmd.args[0]), idx, renderer, assets);
                    st.collidable = IsTrueArg(argS(1));
                }
                return false;
            }
            if (u == "SETGRAVITYONTHING" && cmd.args.size() >= 2) {
                int idx = FindThingByName(cmd.args[0], renderer);
                if (idx >= 0) {
                    auto& st = GetOrInitActorState(CutsceneLibrary::ToUpper(cmd.args[0]), idx, renderer, assets);
                    st.gravityEnabled = !IsFalseArg(cmd.args[1]);
                }
                return false;
            }
            if (u == "LOOKATNOTHING" && !cmd.args.empty()) {
                std::string k = CutsceneLibrary::ToUpper(cmd.args[0]);
                int idx = FindThingByName(k, renderer);
                if (idx >= 0) {
                    auto& st = GetOrInitActorState(k, idx, renderer, assets);
                    st.lookAtThing = false;
                    st.lookTargetThingIdx = -1;
                    st.lookAtCamera = false;
                }
                return false;
            }
            if (u == "SETTHINGCONSCIOUS" && !cmd.args.empty()) {
                std::string k = CutsceneLibrary::ToUpper(cmd.args[0]);
                int idx = FindThingByName(k, renderer);
                if (idx >= 0 && !argS(2).empty() && !IsNullArg(argS(2))) {
                    CreatureAnimAction act;
                    act.logicalOrBankName = argS(2);
                    act.loopCount = 1;
                    act.stayOnLastFrame = true;
                    EnqueueScriptPlayAnim(k, idx, act, true, false, true, renderer, assets);
                }
                return false;
            }
            if (u == "SETDOOROPEN" || u == "SETCHESTOPEN") {
                if (!cmd.args.empty()) {
                    std::string k = CutsceneLibrary::ToUpper(cmd.args[0]);
                    int dIdx = FindThingByName(k, renderer);
                    if (dIdx >= 0) {
                        bool open = !IsFalseArg(argS(1));
                        // Toggle CNavSwitchableLeafNode leaves linked to this door UID in the .lev nav quadtree!
                        if (u == "SETDOOROPEN") {
                            const auto& recs = renderer.GetObjects().GetTngRecords();
                            DirectX::XMFLOAT3 dp = {};
                            if (dIdx < static_cast<int>(recs.size()) && recs[dIdx].uid != 0 && GetThingWorldPos(dIdx, renderer, dp)) {
                                navGrid_.SetDoorNavOpen(recs[dIdx].uid, dp, open);
                            }
                        }
                        CreatureAnimAction act;
                        act.logicalOrBankName = open ? "OPEN" : "CLOSE";
                        act.loopCount = 1;
                        act.stayOnLastFrame = true;
                        EnqueueScriptPlayAnim(k, dIdx, act, true, false, false, renderer, assets);
                    }
                }
                return false;
            }
            if (u == "TELEPORTTHING" && cmd.args.size() >= 2) {
                int aIdx = FindThingByName(cmd.args[0], renderer);
                int mIdx = FindThingByName(cmd.args[1], renderer);
                DirectX::XMFLOAT3 mp;
                if (aIdx >= 0 && GetThingWorldPos(mIdx, renderer, mp)) {
                    bool forceNav = !IsFalseArg(argS(2));
                    if (forceNav) {
                        DirectX::XMFLOAT3 navPt;
                        if (navGrid_.FindNearestNavigableWorldPos(mp, renderer, navPt, 6)) mp = navPt;
                    }
                    SetThingWorldPos(aIdx, renderer, mp);
                    CopyThingOrientation(aIdx, mIdx, renderer);
                }
                return false;
            }
            if (u == "SETHOMEPOSTHING" && !cmd.args.empty()) {
                int aIdx = FindThingByName(cmd.args[0], renderer);
                auto it = savedStates_.find(aIdx);
                if (aIdx >= 0 && it != savedStates_.end()) {
                    auto& objs = renderer.GetObjects();
                    auto& recs = objs.GetTngRecords();
                    if (aIdx < static_cast<int>(recs.size())) {
                        recs[aIdx].posFable = it->second.posFable;
                        objs.SyncThingFromRecord(aIdx);
                    }
                }
                return false;
            }
            if (u == "PUTINFRONTOF" && cmd.args.size() >= 3) {
                int aIdx = FindThingByName(cmd.args[0], renderer);
                int tIdx = FindThingByName(cmd.args[1], renderer);
                DirectX::XMFLOAT3 tp, tf;
                if (aIdx >= 0 && GetThingWorldPos(tIdx, renderer, tp) && GetThingForwardDX(tIdx, renderer, tf)) {
                    float dist = argF(2, 1.5f);
                    DirectX::XMFLOAT3 dst = { tp.x + tf.x * dist, tp.y, tp.z + tf.z * dist };
                    float gh = dst.y;
                    if (renderer.SampleTerrainHeight(dst.x, dst.z, gh)) dst.y = gh;
                    SetThingWorldPos(aIdx, renderer, dst);
                    FaceThingTowards(aIdx, tIdx, renderer, true);
                }
                return false;
            }
            if (u == "TELEPORTTOHSP" && !cmd.args.empty()) {
                int hIdx = FindThingByName("HERO", renderer);
                int mIdx = FindThingByName(cmd.args[0], renderer);
                DirectX::XMFLOAT3 mp;
                if (hIdx >= 0 && GetThingWorldPos(mIdx, renderer, mp)) {
                    SetThingWorldPos(hIdx, renderer, mp);
                    CopyThingOrientation(hIdx, mIdx, renderer);
                    return stepOneScriptFrame();
                }
                return false;
            }
            if (u == "SLIDETELEPORT" && cmd.args.size() >= 3) {
                // Global SlideTeleport thing, startMarker, endMarker, [steps=100], [rotate=true] (blocking in Fable!)
                std::string aKey = CutsceneLibrary::ToUpper(cmd.args[0]);
                int aIdx = FindThingByName(aKey, renderer);
                int smIdx = FindThingByName(cmd.args[1], renderer);
                int emIdx = FindThingByName(cmd.args[2], renderer);
                DirectX::XMFLOAT3 sp, ep;
                if (aIdx >= 0 && GetThingWorldPos(smIdx, renderer, sp) && GetThingWorldPos(emIdx, renderer, ep)) {
                    int steps = (std::max)(1, argI(3, 100));
                    bool rot = !IsFalseArg(argS(4));
                    float startYaw = rot ? std::atan2(ep.x - sp.x, ep.z - sp.z) : GetThingYawRad(smIdx, renderer);
                    float yawDelta = rot ? 3.14159265f : 0.0f;
                    if (instantMode) {
                        SetThingWorldPos(aIdx, renderer, ep);
                        SetThingYaw(aIdx, renderer, startYaw + yawDelta);
                    }
                    else {
                        SetThingWorldPos(aIdx, renderer, sp);
                        activeSlideTask_ = { true, aIdx, sp, ep, startYaw, yawDelta, rot, 0.0f, static_cast<float>(steps) / 15.0f };
                        return true;
                    }
                }
                return false;
            }
            if (u == "PLAYOBJECTANIM" && cmd.args.size() >= 2) {
                std::string oKey = CutsceneLibrary::ToUpper(cmd.args[0]);
                int oIdx = FindThingByName(oKey, renderer);
                if (oIdx >= 0) {
                    CreatureAnimAction act;
                    act.logicalOrBankName = cmd.args[1];
                    act.loopCount = IsTrueArg(argS(2)) ? -1 : 1;
                    act.stayOnLastFrame = true;
                    EnqueueScriptPlayAnim(oKey, oIdx, act, true, false, false, renderer, assets);
                    if (animPauseFlag_) return stepOneScriptFrame();
                }
                return false;
            }
            if (u == "PUTINHEROHANDS" && !cmd.args.empty()) {
                int hIdx = FindThingByName("HERO", renderer);
                if (hIdx >= 0) {
                    auto& hst = GetOrInitActorState("HERO", hIdx, renderer, assets);
                    if (IsNullArg(cmd.args[0])) {
                        AttachHeldItemToActor(hst, "NULL", true, renderer, assets);
                    }
                    else if (CutsceneLibrary::ToUpper(argS(1)) == "NAME") {
                        AttachHeldItemToActor(hst, cmd.args[0], true, renderer, assets);
                    }
                    else {
                        int objIdx = FindThingByName(cmd.args[0], renderer);
                        if (objIdx >= 0) {
                            const auto& recs = renderer.GetObjects().GetTngRecords();
                            if (objIdx < static_cast<int>(recs.size())) {
                                AttachHeldItemToActor(hst, recs[objIdx].defType, true, renderer, assets);
                            }
                        }
                        else {
                            AttachHeldItemToActor(hst, cmd.args[0], true, renderer, assets);
                        }
                    }
                }
                return false;
            }
            if (u == "PUTUPYOURSWORDS" || u == "REMOVEHEROWEAPONS") {
                int hIdx = FindThingByName("HERO", renderer);
                if (hIdx >= 0 && !IsFalseArg(argS(0))) {
                    auto& hst = GetOrInitActorState("HERO", hIdx, renderer, assets);
                    AttachHeldItemToActor(hst, "NULL", true, renderer, assets);
                    AttachHeldItemToActor(hst, "NULL", false, renderer, assets);
                }
                return false;
            }

            // --- CROWD MACROS (dene_scripting_tools.cpp:3626-4376) ---
            if ((u == "CROWDCREATE" || u == "CROWDCREATEMIXED") && cmd.args.size() >= 3) {
                bool mixed = (u == "CROWDCREATEMIXED" && cmd.args.size() >= 4);
                std::string defA = cmd.args[0];
                std::string defB = mixed ? cmd.args[1] : cmd.args[0];
                std::string markerName = mixed ? cmd.args[2] : cmd.args[1];
                std::string crowdName = CutsceneLibrary::ToUpper(mixed ? cmd.args[3] : cmd.args[2]);
                if (!crowds_.count(crowdName) || crowds_[crowdName].empty()) {
                    std::vector<int> markers;
                    FindAllThingsByScriptName(markerName, renderer, markers);
                    auto& members = crowds_[crowdName];
                    const auto& recs = renderer.GetObjects().GetTngRecords();
                    for (size_t i = 0; i < markers.size(); ++i) {
                        DirectX::XMFLOAT3 mp;
                        if (!GetThingWorldPos(markers[i], renderer, mp)) continue;
                        const DirectX::XMFLOAT3* optFwd = (markers[i] < static_cast<int>(recs.size())) ? &recs[markers[i]].fwdFable : nullptr;
                        std::string chosenDef = (mixed && (std::rand() % 2 == 1)) ? defA : defB;
                        int nIdx = SpawnTempActor(renderer, assets, chosenDef, mp, crowdName, optFwd);
                        if (nIdx >= 0) {
                            std::string mk = crowdName + std::to_string(i);
                            actorBindings_[mk] = nIdx;
                            GetOrInitActorState(mk, nIdx, renderer, assets);
                            members.push_back(mk);
                        }
                    }
                }
                return false;
            }
            if (u == "CROWDACQUIRE" && !cmd.args.empty()) {
                std::string crowdId = cmd.args[0];
                std::string crowdName = CutsceneLibrary::ToUpper((cmd.args.size() >= 2 && !cmd.args[1].empty()) ? cmd.args[1] : crowdId);
                if (!crowds_.count(crowdName)) {
                    std::string mode = CutsceneLibrary::ToUpper(argS(3));
                    std::vector<int> found;
                    const auto& recs = renderer.GetObjects().GetTngRecords();
                    if (mode == "DEF") {
                        std::string idUp = CutsceneLibrary::ToUpper(crowdId);
                        for (int i = 0; i < static_cast<int>(recs.size()); ++i) {
                            if (CutsceneLibrary::ToUpper(recs[i].defType) == idUp) found.push_back(i);
                        }
                    }
                    else if (mode == "CONSEC") {
                        for (int ci = 0; ci < 128; ++ci) {
                            int idx = FindThingByName(crowdId + std::to_string(ci), renderer);
                            if (idx < 0) break;
                            found.push_back(idx);
                        }
                    }
                    else {
                        FindAllThingsByScriptName(crowdId, renderer, found);
                    }
                    if (IsTrueArg(argS(4))) {
                        found.erase(std::remove_if(found.begin(), found.end(), [&](int idx) {
                            return !recs[idx].scriptName.empty() && recs[idx].scriptName != "NULL";
                        }), found.end());
                    }
                    auto& members = crowds_[crowdName];
                    for (size_t i = 0; i < found.size(); ++i) {
                        std::string mk = crowdName + std::to_string(i);
                        actorBindings_[mk] = found[i];
                        GetOrInitActorState(mk, found[i], renderer, assets);
                        members.push_back(mk);
                    }
                }
                return false;
            }
            if (u == "CROWDCOLLIDE" && !cmd.args.empty()) {
                auto it = crowds_.find(CutsceneLibrary::ToUpper(cmd.args[0]));
                if (it != crowds_.end()) {
                    bool col = IsTrueArg(argS(1));
                    for (const auto& mk : it->second) {
                        int aIdx = FindThingByName(mk, renderer);
                        if (aIdx >= 0) GetOrInitActorState(mk, aIdx, renderer, assets).collidable = col;
                    }
                }
                return false;
            }
            if (u == "CROWDLOOKTO" && cmd.args.size() >= 2) {
                std::string cName = CutsceneLibrary::ToUpper(cmd.args[0]);
                auto it = crowds_.find(cName);
                if (it != crowds_.end()) {
                    bool nothing = (CutsceneLibrary::ToUpper(cmd.args[1]) == "NOTHING" || IsNullArg(cmd.args[1]));
                    int tIdx = nothing ? -1 : FindThingByName(cmd.args[1], renderer);
                    for (const auto& mk : it->second) {
                        int aIdx = FindThingByName(mk, renderer);
                        if (aIdx < 0) continue;
                        auto& st = GetOrInitActorState(mk, aIdx, renderer, assets);
                        st.lookAtThing = (!nothing && tIdx >= 0);
                        st.lookTargetThingIdx = tIdx;
                        if (st.lookAtThing) FaceThingTowards(aIdx, tIdx, renderer, true);
                    }
                }
                return false;
            }
            if (u == "CROWDLOOKAT" && cmd.args.size() >= 2) {
                int tIdx = FindThingByName(cmd.args[1], renderer);
                if (tIdx >= 0) {
                    std::vector<int> list;
                    FindAllThingsByScriptName(cmd.args[0], renderer, list);
                    for (int aIdx : list) FaceThingTowards(aIdx, tIdx, renderer, true);
                }
                return stepOneScriptFrame();
            }
            if ((u == "CROWDANIMATE" || u == "CROWDCOMBATANIMATE") && cmd.args.size() >= 2) {
                std::string cName = CutsceneLibrary::ToUpper(cmd.args[0]);
                auto it = crowds_.find(cName);
                if (it != crowds_.end() && !it->second.empty()) {
                    bool isCombat = (u == "CROWDCOMBATANIMATE");
                    float dur = argF(2, 0.0f);
                    float interval = argF(3, 0.0f);
                    float randRange = argF(4, 0.0f);
                    bool seq = !isCombat && IsTrueArg(argS(5));
                    bool loop = !isCombat && IsTrueArg(argS(6));
                    int loops = loop ? (argI(7, -1) <= 0 ? -1 : argI(7, -1)) : 1;
                    bool overwrite = isCombat ? IsTrueArg(argS(5)) : IsTrueArg(argS(8));
                    bool queue = isCombat && IsTrueArg(argS(6));

                    if (interval <= 0.0001f || instantMode || dur <= 0.01f) {
                        for (const auto& mk : it->second) {
                            int aIdx = FindThingByName(mk, renderer);
                            if (aIdx >= 0) {
                                CreatureAnimAction act;
                                act.logicalOrBankName = cmd.args[1];
                                act.loopCount = loops;
                                act.useMovement = isCombat;
                                act.isCombatAnim = isCombat;
                                EnqueueScriptPlayAnim(mk, aIdx, act, overwrite, queue, true, renderer, assets);
                            }
                        }
                    }
                    else {
                        activeCrowdAnimTask_ = {};
                        activeCrowdAnimTask_.active = true;
                        activeCrowdAnimTask_.combat = isCombat;
                        activeCrowdAnimTask_.members = it->second;
                        activeCrowdAnimTask_.animName = cmd.args[1];
                        activeCrowdAnimTask_.duration = dur;
                        activeCrowdAnimTask_.elapsed = 0.0f;
                        activeCrowdAnimTask_.interval = (std::max)(isCombat ? 0.05f : 0.01f, interval);
                        activeCrowdAnimTask_.nextTriggerTime = 0.0f;
                        activeCrowdAnimTask_.randomRange = (std::max)(0.0f, randRange);
                        activeCrowdAnimTask_.sequential = seq;
                        activeCrowdAnimTask_.seqCursor = 0;
                        activeCrowdAnimTask_.loop = loop;
                        activeCrowdAnimTask_.loopCount = loops;
                        activeCrowdAnimTask_.overwrite = overwrite;
                        activeCrowdAnimTask_.queue = queue;
                        return true;
                    }
                }
                return false;
            }
            if (u == "CROWDCLEARACTIONS" && !cmd.args.empty()) {
                std::string cName = CutsceneLibrary::ToUpper(cmd.args[0]);
                auto it = crowds_.find(cName);
                if (it != crowds_.end()) {
                    for (const auto& mk : it->second) {
                        int aIdx = FindThingByName(mk, renderer);
                        if (aIdx >= 0) {
                            auto& st = GetOrInitActorState(mk, aIdx, renderer, assets);
                            ClearActorAllActions(st, true);
                        }
                    }
                }
                return stepOneScriptFrame();
            }
            if (u == "CROWDMOVE" && cmd.args.size() >= 4) {
                std::string cName = CutsceneLibrary::ToUpper(cmd.args[0]);
                auto it = crowds_.find(cName);
                int tIdx = FindThingByName(cmd.args[1], renderer);
                DirectX::XMFLOAT3 tp;
                if (it != crowds_.end() && GetThingWorldPos(tIdx, renderer, tp)) {
                    float rng = argF(2, 1.0f);
                    std::string mode = CutsceneLibrary::ToUpper(cmd.args[3]);
                    if (mode != "RUN" && mode != "SNEAK") mode = "WALK";
                    int dynTarget = -1;
                    const auto& things = renderer.GetObjects().GetThings();
                    if (tIdx >= 0 && tIdx < static_cast<int>(things.size()) && things[tIdx].isCreature) dynTarget = tIdx;
                    for (const auto& mk : it->second) {
                        int aIdx = FindThingByName(mk, renderer);
                        if (aIdx >= 0) EnqueueScriptMoveTo(mk, aIdx, tp, rng, mode, true, false, true, -1, renderer, assets, dynTarget);
                    }
                    return stepOneScriptFrame();
                }
                return false;
            }
            if (u == "CROWDTELEPORTRIPPLE" && cmd.args.size() >= 4) {
                auto it = crowds_.find(CutsceneLibrary::ToUpper(cmd.args[0]));
                if (it != crowds_.end() && !it->second.empty()) {
                    if (IsFalseArg(argS(4))) {
                        for (size_t i = 0; i < it->second.size(); ++i) {
                            int aIdx = FindThingByName(it->second[i], renderer);
                            int mIdx = FindThingByName(cmd.args[1] + std::to_string(i), renderer);
                            DirectX::XMFLOAT3 mp;
                            if (aIdx >= 0 && GetThingWorldPos(mIdx, renderer, mp)) {
                                SetThingWorldPos(aIdx, renderer, mp);
                                CopyThingOrientation(aIdx, mIdx, renderer);
                            }
                        }
                    }
                    if (!instantMode) {
                        activeCrowdRippleTask_.active = true;
                        activeCrowdRippleTask_.members = it->second;
                        activeCrowdRippleTask_.markerPrefix = cmd.args[1];
                        activeCrowdRippleTask_.preDelay = (std::max)(0.0f, argF(2, 0.0f));
                        activeCrowdRippleTask_.duration = (std::max)(0.1f, argF(3, 1.0f));
                        activeCrowdRippleTask_.elapsed = 0.0f;
                        activeCrowdRippleTask_.nextMarkerIdx = static_cast<int>(it->second.size());
                        activeCrowdRippleTask_.nextMemberIdx = 0;
                        activeCrowdRippleTask_.stepCooldown = 0.0f;
                        return true;
                    }
                }
                return false;
            }
            if (u == "CROWDTELEPORT" && cmd.args.size() >= 2) {
                std::vector<int> markers;
                FindAllThingsByScriptName(cmd.args[1], renderer, markers);
                if (IsFalseArg(argS(2))) {
                    std::vector<int> members;
                    FindAllThingsByScriptName(cmd.args[0], renderer, members);
                    for (size_t i = 0; i < members.size() && i < markers.size(); ++i) {
                        DirectX::XMFLOAT3 mp;
                        if (GetThingWorldPos(markers[i], renderer, mp)) {
                            SetThingWorldPos(members[i], renderer, mp);
                            CopyThingOrientation(members[i], markers[i], renderer);
                        }
                    }
                }
                else {
                    auto it = crowds_.find(CutsceneLibrary::ToUpper(cmd.args[0]));
                    if (it != crowds_.end()) {
                        for (size_t i = 0; i < it->second.size() && i < markers.size(); ++i) {
                            int aIdx = FindThingByName(it->second[i], renderer);
                            DirectX::XMFLOAT3 mp;
                            if (aIdx >= 0 && GetThingWorldPos(markers[i], renderer, mp)) {
                                SetThingWorldPos(aIdx, renderer, mp);
                                CopyThingOrientation(aIdx, markers[i], renderer);
                            }
                        }
                    }
                }
                return false;
            }
            if (u == "CROWDRIPPLEPOSITION" && cmd.args.size() >= 2) {
                auto it = crowds_.find(CutsceneLibrary::ToUpper(cmd.args[0]));
                if (it != crowds_.end()) {
                    for (size_t i = 0; i < it->second.size(); ++i) {
                        int aIdx = FindThingByName(it->second[i], renderer);
                        int mIdx = FindThingByName(cmd.args[1] + std::to_string(i), renderer);
                        DirectX::XMFLOAT3 mp;
                        if (aIdx >= 0 && GetThingWorldPos(mIdx, renderer, mp)) {
                            SetThingWorldPos(aIdx, renderer, mp);
                            CopyThingOrientation(aIdx, mIdx, renderer);
                        }
                    }
                }
                return false;
            }
            if (u == "CROWDKILL" && !cmd.args.empty()) {
                std::vector<int> killList;
                auto it = crowds_.find(CutsceneLibrary::ToUpper(cmd.args[0]));
                if (it != crowds_.end() && !IsFalseArg(argS(3))) {
                    for (const auto& mk : it->second) {
                        int aIdx = FindThingByName(mk, renderer);
                        if (aIdx >= 0) killList.push_back(aIdx);
                    }
                }
                else {
                    FindAllThingsByScriptName(cmd.args[0], renderer, killList);
                }
                float killTime = (std::max)(0.0f, argF(1, 0.0f));
                if (instantMode || killTime <= 0.01f || killList.empty()) {
                    for (int aIdx : killList) renderer.GetObjects().SetThingHidden(aIdx, true);
                }
                else {
                    activeCrowdKillTask_.active = true;
                    activeCrowdKillTask_.thingIndices = std::move(killList);
                    activeCrowdKillTask_.cursor = 0;
                    activeCrowdKillTask_.elapsed = 0.0f;
                    activeCrowdKillTask_.duration = killTime;
                    activeCrowdKillTask_.stepInterval = (std::max)(1.0f / 15.0f, killTime / static_cast<float>(activeCrowdKillTask_.thingIndices.size()));
                    activeCrowdKillTask_.accum = activeCrowdKillTask_.stepInterval;
                    return true;
                }
                return false;
            }

            // --- PARTICLE EFFECTS ---
            if (u == "CREATEEFFECT" && cmd.args.size() >= 2) {
                int mIdx = FindThingByName(cmd.args[1], renderer);
                DirectX::XMFLOAT3 mp;
                if (GetThingWorldPos(mIdx, renderer, mp)) {
                    mp.y += argF(3, 0.0f);
                    renderer.GetParticles().AddRuntimeEffect(cmd.args[0], mp, argS(2), &assets);
                }
                return false;
            }
            if (u == "DUMMYEFFECT" && cmd.args.size() >= 3) {
                int sIdx = FindThingByName(cmd.args[1], renderer);
                if (sIdx >= 0) {
                    std::string dummyName = argS(2);
                    std::string tag = argS(3);
                    if (tag.empty()) tag = "__DUMMY_" + std::to_string(dummyParticleLinks_.size());
                    DirectX::XMFLOAT3 sp;
                    if (!renderer.GetObjects().GetThingDummyWorldPos(sIdx, dummyName, sp)) {
                        if (!GetThingWorldPos(sIdx, renderer, sp)) return false;
                        std::string dumUp = CutsceneLibrary::ToUpper(dummyName);
                        if (dumUp.find("HEAD") != std::string::npos) sp.y += 1.65f;
                        else if (dumUp.find("FOOT") == std::string::npos && dumUp.find("GROUND") == std::string::npos) sp.y += 1.1f;
                    }
                    if (renderer.GetParticles().AddRuntimeEffect(cmd.args[0], sp, tag, &assets)) {
                        dummyParticleLinks_.push_back({ tag, sIdx, dummyName });
                    }
                }
                return false;
            }
            if (u == "REMOVEEFFECT" && !cmd.args.empty()) {
                renderer.GetParticles().RemoveRuntimeEffect(cmd.args[0]);
                dummyParticleLinks_.erase(
                    std::remove_if(dummyParticleLinks_.begin(), dummyParticleLinks_.end(),
                        [&](const CutsceneDummyParticleLink& l) { return l.runtimeTag == cmd.args[0]; }),
                    dummyParticleLinks_.end());
                return false;
            }
            // Audio & gameplay-only commands safely ignored (PlaySound, PlayMusic, CacheMusic, EnableSounds, MuteSounds,
            // DoCameraPreloading, CameraPreload, GiveHero*, GiveGold, TakeFromHero, TakeObjectFromHero, etc.)
            return false;
        }

        // =========================================================================
        // ACTOR-SCOPED COMMANDS (ACTOR.Command)
        // =========================================================================
        std::string actorKey = CutsceneLibrary::ToUpper(cmd.actor);
        int actorIdx = FindThingByName(actorKey, renderer);
        if (actorIdx < 0) return false;

        auto& st = GetOrInitActorState(actorKey, actorIdx, renderer, assets);

        if (u == "TELEPORT" || u == "TELEPORTTO") {
            if (!cmd.args.empty()) {
                int mIdx = FindThingByName(cmd.args[0], renderer);
                DirectX::XMFLOAT3 mp;
                if (GetThingWorldPos(mIdx, renderer, mp)) {
                    bool forceNav = !IsFalseArg(argS(1));
                    if (forceNav) {
                        DirectX::XMFLOAT3 navPt;
                        if (navGrid_.FindNearestNavigableWorldPos(mp, renderer, navPt, 6)) mp = navPt;
                    }
                    SetThingWorldPos(actorIdx, renderer, mp);
                    CopyThingOrientation(actorIdx, mIdx, renderer);
                    ClearActorAllActions(st, false);
                }
            }
        }
        else if (u == "TELEPORTINFRONTOF") {
            if (cmd.args.size() >= 2) {
                int tIdx = FindThingByName(cmd.args[0], renderer);
                DirectX::XMFLOAT3 tp, tf;
                if (GetThingWorldPos(tIdx, renderer, tp) && GetThingForwardDX(tIdx, renderer, tf)) {
                    float dist = argF(1, 1.5f);
                    DirectX::XMFLOAT3 dst = { tp.x + tf.x * dist, tp.y, tp.z + tf.z * dist };
                    float gh = dst.y;
                    if (renderer.SampleTerrainHeight(dst.x, dst.z, gh)) dst.y = gh;
                    SetThingWorldPos(actorIdx, renderer, dst);
                    FaceThingTowards(actorIdx, tIdx, renderer, true);
                    ClearActorAllActions(st, false);
                    return stepOneScriptFrame();
                }
            }
        }
        else if (u == "RESETPOS") {
            auto it = savedStates_.find(actorIdx);
            if (it != savedStates_.end()) {
                auto& objs = renderer.GetObjects();
                auto& recs = objs.GetTngRecords();
                if (actorIdx < static_cast<int>(recs.size())) {
                    recs[actorIdx].posFable = it->second.posFable;
                    objs.SyncThingFromRecord(actorIdx);
                }
            }
        }
        else if (u == "SLIDETELEPORT" && cmd.args.size() >= 2) {
            // Actor.SlideTeleport startMarker, endMarker, [steps=100], [blocking=false], [rotate=true]
            int smIdx = FindThingByName(cmd.args[0], renderer);
            int emIdx = FindThingByName(cmd.args[1], renderer);
            DirectX::XMFLOAT3 sp, ep;
            if (GetThingWorldPos(smIdx, renderer, sp) && GetThingWorldPos(emIdx, renderer, ep)) {
                int steps = (std::max)(1, argI(2, 100));
                bool blocking = IsTrueArg(argS(3));
                bool rot = !IsFalseArg(argS(4));
                float startYaw = rot ? std::atan2(ep.x - sp.x, ep.z - sp.z) : GetThingYawRad(smIdx, renderer);
                float yawDelta = rot ? 3.14159265f : 0.0f;
                float dur = static_cast<float>(steps) / 15.0f;
                st.moving = false;
                st.waypoints.clear();
                if (instantMode) {
                    SetThingWorldPos(actorIdx, renderer, ep);
                    if (rot) SetThingYaw(actorIdx, renderer, startYaw + yawDelta);
                }
                else if (blocking) {
                    SetThingWorldPos(actorIdx, renderer, sp);
                    activeSlideTask_ = { true, actorIdx, sp, ep, startYaw, yawDelta, rot, 0.0f, dur };
                    return true;
                }
                else {
                    st.sliding = true;
                    st.moveStartWorld = sp;
                    st.moveTargetWorld = ep;
                    st.slideStartYaw = startYaw;
                    st.slideYawDelta = yawDelta;
                    st.slideElapsed = 0.0f;
                    st.slideDuration = dur;
                    st.slideRotate = rot;
                    SetThingWorldPos(actorIdx, renderer, sp);
                }
            }
        }
        else if (u == "ENTITYSETMAXWALKINGSPEED" || u == "SETENTITYMAXWALKINGSPEED") {
            // Retail Fable (dene_scripting_tools.cpp:1737): 0 resets to default; otherwise meters/frame @ 15Hz!
            float fl = argF(0, 0.0f);
            if (std::fabs(fl) < 1e-5f) st.walkSpeed = st.defaultWalkSpeed;
            else st.walkSpeed = std::clamp(fl * 15.0f, 0.15f, 15.0f);
            if (st.moving && (st.moveKind == "WALK" || st.moveKind == "SNEAK")) {
                st.moveSpeed = (st.moveKind == "SNEAK") ? (st.walkSpeed * 0.5f) : st.walkSpeed;
            }
            return stepOneScriptFrame();
        }
        else if (u == "ENTITYSETMAXRUNNINGSPEED") {
            float fl = argF(0, 0.0f);
            if (std::fabs(fl) < 1e-5f) st.runSpeed = st.defaultRunSpeed;
            else st.runSpeed = std::clamp(fl * 15.0f, 0.3f, 25.0f);
            if (st.moving && st.moveKind == "RUN") {
                st.moveSpeed = st.runSpeed;
            }
            return stepOneScriptFrame();
        }
        else if (u == "WALKTO" || u == "RUNTO" || u == "SNEAKTO" || u == "MOVETO") {
            // Retail Fable (dene_scripting_tools.cpp:1020-1151):
            // .WalkTo/.RunTo/.SneakTo target, [range=0.3], [wait1=false], [wait2=false], [avoidDynamic=true], [walkOnGrass=false], [faceMovement=true]
            if (!cmd.args.empty()) {
                int mIdx = FindThingByName(cmd.args[0], renderer);
                DirectX::XMFLOAT3 mp;
                if (GetThingWorldPos(mIdx, renderer, mp)) {
                    float fRange = argF(1, 0.3f);
                    bool wait = IsTrueArg(argS(2)) || IsTrueArg(argS(3));
                    bool avoidDynamic = !IsFalseArg(argS(4));
                    bool walkOnGrass = IsTrueArg(argS(5));
                    bool faceMov = !IsFalseArg(argS(6));
                    std::string kind = (u == "RUNTO") ? "RUN" : ((u == "SNEAKTO") ? "SNEAK" : "WALK");
                    int dynTarget = -1;
                    const auto& things = renderer.GetObjects().GetThings();
                    if (mIdx >= 0 && mIdx < static_cast<int>(things.size()) && things[mIdx].isCreature) dynTarget = mIdx;
                    EnqueueScriptMoveTo(actorKey, actorIdx, mp, fRange, kind, avoidDynamic, walkOnGrass, faceMov, -1, renderer, assets, dynTarget);
                    if (!instantMode && wait) {
                        waitTaskActor_ = actorKey;
                        return true;
                    }
                    return stepOneScriptFrame();
                }
            }
        }
        else if (u == "WALKUPTOTHING") {
            if (cmd.args.size() >= 2) {
                int tIdx = FindThingByName(cmd.args[0], renderer);
                DirectX::XMFLOAT3 tp, tf;
                if (GetThingWorldPos(tIdx, renderer, tp) && GetThingForwardDX(tIdx, renderer, tf)) {
                    float dist = argF(1, 1.5f);
                    bool isRun = (CutsceneLibrary::ToUpper(argS(3)) == "RUN");
                    DirectX::XMFLOAT3 dst = { tp.x + tf.x * dist, tp.y, tp.z + tf.z * dist };
                    EnqueueScriptMoveTo(actorKey, actorIdx, dst, 0.85f, isRun ? "RUN" : "WALK", true, false, true, tIdx, renderer, assets);
                    if (!instantMode) {
                        waitTaskActor_ = actorKey;
                        return true;
                    }
                }
            }
        }
        else if (u == "FOLLOWNAVROUTE" && !cmd.args.empty()) {
            // .FollowNavRoute markerName, [walk|run|sneak], [wait=false]
            int rIdx = FindThingByName(cmd.args[0], renderer);
            if (rIdx >= 0) {
                std::string mUp = CutsceneLibrary::ToUpper(argS(1));
                std::string kind = (mUp == "RUN") ? "RUN" : ((mUp == "SNEAK") ? "SNEAK" : "WALK");
                bool wait = IsTrueArg(argS(2));
                std::vector<NavWaypoint> routePts;
                DirectX::XMFLOAT3 destPos = {};
                bool hasDest = false;
                CutsceneNavGrid::ExtractPreCalculatedRoute(rIdx, renderer, routePts, destPos, hasDest);
                if (routePts.empty() && hasDest) {
                    DirectX::XMFLOAT3 curPos;
                    if (GetThingWorldPos(actorIdx, renderer, curPos)) {
                        navGrid_.FindPath(curPos, destPos, false, renderer, routePts, st.navRadius, st.minPathCost, st.maxPathCost);
                    }
                }
                else if (routePts.empty()) {
                    DirectX::XMFLOAT3 mp;
                    if (GetThingWorldPos(rIdx, renderer, mp)) {
                        DirectX::XMFLOAT3 curPos;
                        if (GetThingWorldPos(actorIdx, renderer, curPos)) {
                            navGrid_.FindPath(curPos, mp, false, renderer, routePts, st.navRadius, st.minPathCost, st.maxPathCost);
                        }
                    }
                }
                if (!routePts.empty()) {
                    EnqueueScriptFollowRoute(actorKey, actorIdx, routePts, kind, renderer, assets);
                    if (!instantMode && wait) {
                        waitTaskActor_ = actorKey;
                        return true;
                    }
                }
                return stepOneScriptFrame();
            }
        }
        else if (u == "FOLLOWTHING" && !cmd.args.empty()) {
            int tIdx = FindThingByName(cmd.args[0], renderer);
            if (tIdx >= 0) {
                ScriptedActorAction sa;
                sa.kind = EScriptActionKind::FollowThing;
                sa.targetThingIdx = tIdx;
                sa.stopRange = (std::max)(0.4f, argF(1, 1.0f));
                sa.avoidDynamic = true;
                st.scriptQueue.push_back(std::move(sa));
                return stepOneScriptFrame();
            }
        }
        else if (u == "STOPFOLLOWINGTHING") {
            st.scriptQueue.erase(
                std::remove_if(st.scriptQueue.begin(), st.scriptQueue.end(),
                    [](const ScriptedActorAction& a) { return a.kind == EScriptActionKind::FollowThing; }),
                st.scriptQueue.end());
            st.followingThing = false;
            st.followTargetIdx = -1;
            st.moving = false;
            st.waypoints.clear();
            return stepOneScriptFrame();
        }
        else if (u == "SETBOUND") {
            bool bound = !IsFalseArg(argS(0));
            st.locomotionGroupOverride = bound ? "HANDS_BOUND" : "";
            st.idleLookupFailed = false;
        }
        else if (u == "SETSCARED") {
            bool scared = !IsFalseArg(argS(0));
            st.locomotionGroupOverride = scared ? "SCARED" : "";
            st.idleLookupFailed = false;
        }
        else if (u == "SETDRUNK") {
            bool drunk = !IsFalseArg(argS(0));
            st.locomotionGroupOverride = drunk ? "DRUNK" : "";
            st.idleLookupFailed = false;
        }
        else if (u == "COLLIDE") {
            st.collidable = IsTrueArg(argS(0));
        }
        else if (u == "LOOKTOTHING") {
            if (!cmd.args.empty()) {
                int tIdx = FindThingByName(cmd.args[0], renderer);
                if (tIdx >= 0) {
                    st.lookAtCamera = false;
                    st.lookAtThing = true;
                    st.lookTargetThingIdx = tIdx;
                    st.smoothTurnActive = false;
                    FaceThingTowards(actorIdx, tIdx, renderer, true);
                    if (!IsFalseArg(argS(2))) return stepOneScriptFrame();
                }
            }
        }
        else if (u == "LOOKAT") {
            // Retail Fable (dene_scripting_tools.cpp:1857): .LookAt target, [immediate=true], [scriptFrame=true]
            if (!cmd.args.empty()) {
                int tIdx = FindThingByName(cmd.args[0], renderer);
                if (tIdx >= 0) {
                    bool immediate = !IsFalseArg(argS(1));
                    st.lookAtCamera = false;
                    st.lookAtThing = false;
                    st.lookTargetThingIdx = -1;
                    FaceThingTowards(actorIdx, tIdx, renderer, immediate, &st);
                    if (!IsFalseArg(argS(2))) return stepOneScriptFrame();
                }
            }
        }
        else if (u == "LOOKTOCAMERA") {
            bool look = !IsFalseArg(argS(0));
            st.lookAtThing = false;
            st.lookTargetThingIdx = -1;
            st.lookAtCamera = look;
        }
        else if (u == "LOOKATNOTHING") {
            st.lookAtThing = false;
            st.lookTargetThingIdx = -1;
            st.lookAtCamera = false;
        }
        else if (u == "LOOKINDIRECTION" && !cmd.args.empty()) {
            // Retail Fable (dene_scripting_tools.cpp:1879): angle in degrees -> /360 turns, immediate=!IsFalse(args[1])
            st.lookAtThing = false;
            st.lookAtCamera = false;
            float rad = argF(0, 0.0f) * (3.14159265359f / 180.0f);
            bool immediate = !IsFalseArg(argS(1));
            if (immediate) {
                st.smoothTurnActive = false;
                SetThingYaw(actorIdx, renderer, rad);
            }
            else {
                st.smoothTurnActive = true;
                st.targetYawRad = rad;
            }
        }
        else if (u == "PLAYANIMATION") {
            // Retail Fable (dene_scripting_tools.cpp:1232):
            // .PlayAnimation anim, [stay=false], [overwrite=false], [queue=false], [wait=true], [look=false]
            if (!cmd.args.empty()) {
                CreatureAnimAction act;
                act.logicalOrBankName = cmd.args[0];
                act.loopCount = 1;
                act.stayOnLastFrame = IsTrueArg(argS(1));
                act.useMovement = false;
                act.usePhysics = true;
                act.isCombatAnim = false;
                act.allowLook = IsTrueArg(argS(5));
                bool overwrite = IsTrueArg(argS(2));
                bool queue = IsTrueArg(argS(3));
                bool wait = !IsFalseArg(argS(4));
                EnqueueScriptPlayAnim(actorKey, actorIdx, act, overwrite, queue, wait, renderer, assets);
                if (animPauseFlag_) return stepOneScriptFrame();
            }
        }
        else if (u == "PLAYCOMBATANIM" || u == "PLAYCOMBATANIMATION") {
            // Retail Fable (dene_scripting_tools.cpp:1262 & tc_scripted_control.cpp:1941):
            // .PlayCombatAnim anim, [stay=false], [overwrite=false], [queue=false], [wait=true], [physics=true], [repeats=1], [look=false]
            if (!cmd.args.empty()) {
                bool stay = IsTrueArg(argS(1));
                bool overwrite = IsTrueArg(argS(2));
                bool queue = IsTrueArg(argS(3));
                bool wait = !IsFalseArg(argS(4));
                bool physics = !IsFalseArg(argS(5));
                int repeats = (std::max)(1, argI(6, 1));
                bool look = IsTrueArg(argS(7));
                for (int r = 0; r < repeats; ++r) {
                    CreatureAnimAction act;
                    act.logicalOrBankName = cmd.args[0];
                    act.loopCount = 1;
                    act.stayOnLastFrame = stay && (r + 1 == repeats);
                    act.useMovement = true; // SetAlwaysUseMovementInAnim(true)
                    act.usePhysics = physics;
                    act.isCombatAnim = true;
                    act.allowLook = look;
                    EnqueueScriptPlayAnim(actorKey, actorIdx, act, (r == 0) ? overwrite : false, (r == 0) ? queue : true, wait, renderer, assets);
                }
                if (animPauseFlag_) return stepOneScriptFrame();
            }
        }
        else if (u == "PLAYLOOPINGANIM" || u == "PLAYLOOPINGANIMATION") {
            // Retail Fable (dene_scripting_tools.cpp:1299):
            // .PlayLoopingAnim anim, numLoops, [useMovement=false], [overwrite=false], [queue=false], [wait=true], [look=false]
            if (!cmd.args.empty()) {
                int loops = argI(1, -1);
                if (loops <= 0) loops = -1;
                CreatureAnimAction act;
                act.logicalOrBankName = cmd.args[0];
                act.loopCount = loops;
                act.stayOnLastFrame = false;
                act.useMovement = IsTrueArg(argS(2));
                act.usePhysics = true;
                act.isCombatAnim = false;
                act.allowLook = IsTrueArg(argS(6));
                bool overwrite = IsTrueArg(argS(3));
                bool queue = IsTrueArg(argS(4));
                bool wait = !IsFalseArg(argS(5));
                EnqueueScriptPlayAnim(actorKey, actorIdx, act, overwrite, queue, wait, renderer, assets);
                if (animPauseFlag_) return stepOneScriptFrame();
            }
        }
        else if (u == "WAITPLAYANIMATION") {
            // Retail Fable (dene_scripting_tools.cpp:1330):
            // .WaitPlayAnimation anim, [overwrite=false], [queue=false], [wait=true], [combat=false]
            if (!cmd.args.empty()) {
                bool overwrite = IsTrueArg(argS(1));
                bool queue = IsTrueArg(argS(2));
                bool wait = !IsFalseArg(argS(3));
                bool combat = IsTrueArg(argS(4));
                CreatureAnimAction act;
                act.logicalOrBankName = cmd.args[0];
                act.loopCount = 1;
                act.stayOnLastFrame = false;
                act.useMovement = combat;
                act.usePhysics = true;
                act.isCombatAnim = combat;
                EnqueueScriptPlayAnim(actorKey, actorIdx, act, overwrite, queue, wait, renderer, assets);
                if (!instantMode) {
                    waitTaskActor_ = actorKey;
                    return true;
                }
            }
        }
        else if (u == "WAITFORANIMATIONEVENT" && !cmd.args.empty()) {
            if (!instantMode && st.animActive && st.animDuration > 1e-4f) {
                float normT = 0.5f;
                if (!animEventBank_.FindEventTime(assets.GetGameRoot(), st.animBankName, cmd.args[0], normT)) {
                    normT = 0.85f;
                }
                if ((st.animTime / st.animDuration) < normT) {
                    waitAnimEventActive_ = true;
                    waitAnimEventActor_ = actorKey;
                    waitAnimEventNormTime_ = normT;
                    return true;
                }
            }
        }
        else if (u == "WAITFORUNDERRADIUS" && cmd.args.size() >= 2) {
            if (!instantMode) {
                int tIdx = FindThingByName(cmd.args[0], renderer);
                float r = (std::max)(0.05f, argF(1, 1.0f));
                DirectX::XMFLOAT3 pA, pB;
                if (tIdx >= 0 && GetThingWorldPos(actorIdx, renderer, pA) && GetThingWorldPos(tIdx, renderer, pB)) {
                    float dx = pA.x - pB.x, dy = pA.y - pB.y, dz = pA.z - pB.z;
                    if (dx * dx + dy * dy + dz * dz >= r * r) {
                        waitUnderRadiusActive_ = true;
                        waitUnderActorIdx_ = actorIdx;
                        waitUnderTargetIdx_ = tIdx;
                        waitUnderRadius_ = r;
                        waitUnderTimeout_ = 15.0f;
                        return true;
                    }
                }
            }
        }
        else if (u == "CLEARCOMMANDS" || u == "CLEARACTIONS") {
            ClearActorAllActions(st, true);
            if (!IsTrueArg(argS(0))) return stepOneScriptFrame();
        }
        else if (u == "DRAWABLE") {
            bool hide = !cmd.args.empty() && IsFalseArg(cmd.args[0]);
            renderer.GetObjects().SetThingHidden(actorIdx, hide);
        }
        else if (u == "SETALPHA" && !cmd.args.empty()) {
            float a = std::clamp(argF(0, 1.0f), 0.0f, 1.0f);
            renderer.GetObjects().SetThingHidden(actorIdx, a <= 0.005f);
            renderer.GetObjects().SetThingAlpha(actorIdx, a);
        }
        else if (u == "FADEIN") {
            // Retail Fable (dene_scripting_tools.cpp:2027): .FadeIn secs, [finalAlpha=1], [startAlpha=0] (blocking!)
            float dur = argF(0, 0.5f);
            float finalA = std::clamp(argF(1, 1.0f), 0.0f, 1.0f);
            float startA = std::clamp(argF(2, 0.0f), 0.0f, 1.0f);
            renderer.GetObjects().SetThingHidden(actorIdx, false);
            if (instantMode || dur <= 0.01f) {
                renderer.GetObjects().SetThingAlpha(actorIdx, finalA);
            }
            else {
                renderer.GetObjects().SetThingAlpha(actorIdx, startA);
                activeFadeTask_ = { true, actorIdx, -1, false, startA, finalA, 0.0f, dur };
                return true;
            }
        }
        else if (u == "FADEOUT") {
            // Retail Fable (dene_scripting_tools.cpp:2083): .FadeOut secs, [fader2], [initAlpha=1], [finalAlpha=0] (blocking!)
            float dur = argF(0, 0.5f);
            int fader2Idx = (!IsNullArg(argS(1))) ? FindThingByName(argS(1), renderer) : -1;
            float initA = std::clamp(argF(2, 1.0f), 0.0f, 1.0f);
            float finalA = std::clamp(argF(3, 0.0f), 0.0f, 1.0f);
            if (instantMode || dur <= 0.01f) {
                renderer.GetObjects().SetThingHidden(actorIdx, finalA <= 0.005f);
                renderer.GetObjects().SetThingAlpha(actorIdx, finalA);
                if (fader2Idx >= 0) {
                    renderer.GetObjects().SetThingHidden(fader2Idx, finalA <= 0.005f);
                    renderer.GetObjects().SetThingAlpha(fader2Idx, finalA);
                }
            }
            else {
                activeFadeTask_ = { true, actorIdx, fader2Idx, false, initA, finalA, 0.0f, dur };
                return true;
            }
        }
        else if (u == "FADECROSS" && cmd.args.size() >= 2) {
            // Retail Fable (dene_scripting_tools.cpp:2117): .FadeCross thing2, secs (thing1 1->0, thing2 0->1)
            int t2Idx = FindThingByName(cmd.args[0], renderer);
            float dur = (std::max)(0.05f, argF(1, 1.0f));
            if (instantMode) {
                renderer.GetObjects().SetThingHidden(actorIdx, true);
                renderer.GetObjects().SetThingAlpha(actorIdx, 0.0f);
                if (t2Idx >= 0) {
                    renderer.GetObjects().SetThingHidden(t2Idx, false);
                    renderer.GetObjects().SetThingAlpha(t2Idx, 1.0f);
                }
            }
            else {
                if (t2Idx >= 0) renderer.GetObjects().SetThingHidden(t2Idx, false);
                activeFadeTask_ = { true, actorIdx, t2Idx, true, 1.0f, 0.0f, 0.0f, dur };
                return true;
            }
        }
        else if (u == "SETAPPEARANCESEED" && !cmd.args.empty()) {
            SaveStateIfNeeded(actorIdx, renderer);
            auto& objs = renderer.GetObjects();
            auto& recs = objs.GetTngRecords();
            if (actorIdx < static_cast<int>(recs.size())) {
                recs[actorIdx].GetOrAddCtc("CTCRandomAppearanceMorph").SetProp("Seed", std::to_string(argI(0, 0)));
                objs.SyncThingFromRecord(actorIdx);
            }
        }
        else if (u == "TURNINTO" && !cmd.args.empty()) {
            SaveStateIfNeeded(actorIdx, renderer);
            auto& objs = renderer.GetObjects();
            auto& recs = objs.GetTngRecords();
            if (actorIdx < static_cast<int>(recs.size())) {
                recs[actorIdx].defType = cmd.args[0];
                objs.ClearThingAnimation(actorIdx);
                objs.SyncThingFromRecord(actorIdx);
                // Refresh default speeds for new creature form
                RefreshActorDefaultSpeeds(st, actorIdx, renderer, assets);
            }
        }
        else if (u == "HOLDINHAND" && !cmd.args.empty()) {
            bool rightHand = IsTrueArg(argS(1));
            AttachHeldItemToActor(st, cmd.args[0], rightHand, renderer, assets);
            return stepOneScriptFrame();
        }
        else if (u == "SHEATHE") {
            std::string wUp = CutsceneLibrary::ToUpper(argS(0));
            if (wUp.empty() || (wUp != "MELEE" && wUp != "RANGED" && wUp != "FALSE" && wUp != "NONE")) {
                AttachHeldItemToActor(st, "NULL", true, renderer, assets);
                AttachHeldItemToActor(st, "NULL", false, renderer, assets);
            }
        }
        else if (u == "DECAPITATE") {
            CreatureAnimAction act;
            act.logicalOrBankName = "DEATH";
            act.loopCount = 1;
            act.stayOnLastFrame = true;
            std::string dummy;
            if (ResolveAnimBankIndex(actorIdx, "DEATH", renderer, assets, dummy) < 0) act.logicalOrBankName = "DIE";
            EnqueueScriptPlayAnim(actorKey, actorIdx, act, true, false, false, renderer, assets);
            return stepOneScriptFrame();
        }
        else if (u == "SPEAK" || u == "DATASPEAK") {
            std::string tag;
            ETextGroupSelect method = parseGroupMethod(argS(3));
            int listenerIdx = -1;
            if (u == "DATASPEAK") {
                std::string mid;
                std::string a2 = stripQuotes(argS(2));
                if (CutsceneLibrary::ToUpper(a2) == "DATA") {
                    const auto& recs = renderer.GetObjects().GetTngRecords();
                    if (actorIdx < static_cast<int>(recs.size())) mid = tng_detail::Unquote(recs[actorIdx].scriptData);
                }
                else {
                    mid = a2;
                }
                tag = stripQuotes(argS(0)) + mid + stripQuotes(argS(1));
            }
            else {
                listenerIdx = FindThingByName(argS(0), renderer);
                tag = (cmd.args.size() >= 2) ? stripQuotes(cmd.args[1]) : (!cmd.args.empty() ? stripQuotes(cmd.args[0]) : "");
            }
            if (!IsNullArg(tag)) {
                if (listenerIdx >= 0 && listenerIdx != actorIdx && !st.moving) {
                    FaceThingTowards(actorIdx, listenerIdx, renderer, true);
                }
                TriggerSubtitle(tag, assets.GetGameRoot(), method, displaySubtitlesOverFades);
                if (!instantMode) {
                    waitForDialog_ = true;
                    return true;
                }
            }
        }
        else if (u == "DIALOGSPEAK" || u == "DIALOGUESPEAK" || u == "DIALOGSPEAKSPEAK") {
            // Queues into shared conversation (non-blocking, steps 1 script frame; WaitActiveDialog waits on it!)
            int listenerIdx = FindThingByName(argS(0), renderer);
            std::string tag = stripQuotes(argS(1));
            if (!IsNullArg(tag)) {
                if (IsTrueArg(argS(2)) || !conversationActive_) {
                    conversationQueue_.clear();
                }
                conversationQueue_.push_back({ actorIdx, listenerIdx, tag, ETextGroupSelect::None, displaySubtitlesOverFades });
                if (subtitleTimer <= 0.0f) {
                    PlayNextConversationLine(renderer, assets.GetGameRoot());
                }
                return stepOneScriptFrame();
            }
        }
        else if (u == "INTERACTIVESPEAK") {
            // Retail Fable (dene_scripting_tools.cpp:1647): listener, line1, wait, [line2..line7 in args[3..8]]
            int listenerIdx = FindThingByName(argS(0), renderer);
            std::string line1 = stripQuotes(argS(1));
            if (!IsNullArg(line1)) {
                conversationQueue_.clear();
                conversationQueue_.push_back({ actorIdx, listenerIdx, line1, ETextGroupSelect::None, displaySubtitlesOverFades });
                for (size_t li = 3; li <= 8 && li < cmd.args.size(); ++li) {
                    std::string extra = stripQuotes(cmd.args[li]);
                    if (!IsNullArg(extra)) {
                        conversationQueue_.push_back({ actorIdx, listenerIdx, extra, ETextGroupSelect::None, displaySubtitlesOverFades });
                    }
                }
                PlayNextConversationLine(renderer, assets.GetGameRoot());
                if (!instantMode && IsTrueArg(argS(2))) {
                    waitForDialog_ = true;
                    return true;
                }
                return stepOneScriptFrame();
            }
        }
        else if (u == "INTERACTIVESPEAKGROUP" && cmd.args.size() >= 3) {
            int listenerIdx = FindThingByName(argS(0), renderer);
            std::string baseTag = stripQuotes(cmd.args[1]);
            int lineCount = std::clamp(argI(2, 1), 1, 32);
            conversationQueue_.clear();
            for (int cc = 0; cc < lineCount; ++cc) {
                std::string lineTag = baseTag + "_" + std::to_string((cc + 1) * 10);
                conversationQueue_.push_back({ actorIdx, listenerIdx, lineTag, ETextGroupSelect::None, displaySubtitlesOverFades });
            }
            PlayNextConversationLine(renderer, assets.GetGameRoot());
            return stepOneScriptFrame();
        }
        else if (u == "DIALOGADSPEAK") {
            // Async non-blocking speech (no script frame pause)
            int listenerIdx = FindThingByName(argS(0), renderer);
            std::string tag = stripQuotes(argS(1));
            if (!IsNullArg(tag)) {
                if (listenerIdx >= 0 && listenerIdx != actorIdx && !st.moving) {
                    FaceThingTowards(actorIdx, listenerIdx, renderer, true);
                }
                TriggerSubtitle(tag, assets.GetGameRoot(), parseGroupMethod(argS(3)), false);
            }
        }
        else if (u == "WAITTASK") {
            if (!instantMode && st.IsPerformingScriptTask()) {
                waitTaskActor_ = actorKey;
                return true;
            }
        }

        return false;
    }
};

} // namespace WorldEditor
