// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
// player.cpp
#include "Player.h"
#include "GamePlugin.h"
#include "StdAfx.h"

#include <CryCore/StaticInstanceList.h>
#include <CryNetwork/Rmi.h>
#include <CryRenderer/IRenderer.h>
#include <CrySchematyc/Env/Elements/EnvComponent.h>

// 添加HMD相关头文件
#include <CrySystem/VR/IHMDDevice.h>
#include <CrySystem/VR/IHMDManager.h>
// 添加物理相关头文件
#include <CryPhysics/physinterface.h>
// 添加动画相关头文件（角色与骨骼接口）
#include <CryAnimation/ICryAnimation.h>
#include <CryAnimation/ICryMannequin.h>
#include <CryGame/IGameFramework.h>

#include <DefaultComponents/Audio/ListenerComponent.h>
#include <DefaultComponents/Cameras/CameraComponent.h>
#include <DefaultComponents/Geometry/StaticMeshComponent.h>
#include <DefaultComponents/Input/InputComponent.h>

#include <CrySystem/Scaleform/IFlashUI.h>

namespace {
static void RegisterPlayerComponent(Schematyc::IEnvRegistrar &registrar) {
  Schematyc::CEnvRegistrationScope scope =
      registrar.Scope(IEntity::GetEntityScopeGUID());
  {
    Schematyc::CEnvRegistrationScope componentScope =
        scope.Register(SCHEMATYC_MAKE_ENV_COMPONENT(CPlayerComponent));
  }
}

CRY_STATIC_AUTO_REGISTER_FUNCTION(&RegisterPlayerComponent);
} // namespace

void CPlayerComponent::Initialize() {
	m_vrHands.SetContext(m_pEntity, &m_vrUIInteractor);
	m_vrUIInteractor.SetHumanHandsToggleCallback([this]() {
		const EHandMode prevMode = m_handMode;
		const int nextMode = (static_cast<int>(m_handMode) + 1) % 3;
		m_handMode = static_cast<EHandMode>(nextMode);
		if (prevMode == EHandMode::HandOpenVRSkeleton && m_handMode != EHandMode::HandOpenVRSkeleton)
		{
			m_vrAnimator.ClearDebugCubes();
		}
		const char* modeName =
			(m_handMode == EHandMode::ControllerGrip) ? "A: Controller + Grip" :
			(m_handMode == EHandMode::HandGrip) ? "B: Hand + Grip" :
			"C: Hand + OpenVR Skeleton";
		CryLogAlways("[UIButton] Hand mode -> %s", modeName);
	});
  // Mark the entity to be replicated over the network
  m_pEntity->GetNetEntity()->BindToNetwork();

  // Register the RemoteReviveOnClient function as a Remote Method Invocation
  // (RMI) that can be executed by the server on clients
  SRmi<RMI_WRAP(&CPlayerComponent::RemoteReviveOnClient)>::Register(
      this, eRAT_NoAttach, false, eNRT_ReliableOrdered);
}

struct CPlayerComponent::SLeftHandMannequin
{
  EntityId entityId = 0;
  ICharacterInstance* character = nullptr;
  SAnimationContext* context = nullptr;
  IActionController* controller = nullptr;
  _smart_ptr<IAction> action;
  ~SLeftHandMannequin()
  {
    if (controller) controller->Release();
    action = nullptr;
    delete context;
  }
};

void CPlayerComponent::ResetLeftHandMannequin()
{
  delete m_pLeftHandMannequin;
  m_pLeftHandMannequin = nullptr;
}

void CPlayerComponent::UpdateLeftHandMannequin(float frameTime, float grip)
{
  IEntity* entity = m_pLeftHandEntity;
  if (!entity || !gEnv->pGameFramework) return;
  ICharacterInstance* character = nullptr;
  for (int slot = 0; slot < 8 && !character; ++slot)
    character = entity->GetCharacter(slot);
  if (m_pLeftHandMannequin &&
      (m_pLeftHandMannequin->entityId != entity->GetId() ||
       m_pLeftHandMannequin->character != character))
    ResetLeftHandMannequin();
  if (!character) return;
  if (!m_pLeftHandMannequin)
  {
    IMannequin& mannequin = gEnv->pGameFramework->GetMannequinInterface();
    IAnimationDatabaseManager& db = mannequin.GetAnimationDatabaseManager();
    const SControllerDef* def = db.LoadControllerDef(
        "Animations/Mannequin/Hands/Left/LeftHandControllerDefinition.xml");
    const IAnimationDatabase* adb = db.Load("Animations/Mannequin/Hands/Left/LeftHand.adb");
    if (!def || !adb) return;
    const TagID scope = def->m_scopeContexts.Find("LeftHandCharacter");
    const FragmentID fragment = def->m_fragmentIDs.Find("Grip");
    if (scope == TAG_ID_INVALID || fragment == FRAGMENT_ID_INVALID) return;
    SLeftHandMannequin* state = new SLeftHandMannequin();
    state->entityId = entity->GetId();
    state->character = character;
    state->context = new SAnimationContext(*def);
    state->controller = mannequin.CreateActionController(entity, *state->context);
    if (!state->controller) { delete state; return; }
    state->controller->SetScopeContext(scope, *entity, character, adb);
    state->action = new TAction<SAnimationContext>(0, fragment);
    state->controller->Queue(*state->action);
    m_pLeftHandMannequin = state;
  }
  m_pLeftHandMannequin->controller->Update(frameTime);
  character->GetISkeletonAnim()->SetDesiredMotionParam(
      eMotionParamID_BlendWeight, clamp_tpl(grip, 0.0f, 1.0f), 0.0f);
}

struct CPlayerComponent::SRightHandMannequin
{
  EntityId entityId = 0;
  ICharacterInstance* character = nullptr;
  SAnimationContext* context = nullptr;
  IActionController* controller = nullptr;
  _smart_ptr<IAction> action;
  ~SRightHandMannequin()
  {
    if (controller) controller->Release();
    action = nullptr;
    delete context;
  }
};

void CPlayerComponent::ResetRightHandMannequin()
{
  delete m_pRightHandMannequin;
  m_pRightHandMannequin = nullptr;
}

void CPlayerComponent::UpdateRightHandMannequin(float frameTime, float grip)
{
  IEntity* entity = m_pRightHandEntity;
  if (!entity || !gEnv->pGameFramework) return;
  ICharacterInstance* character = nullptr;
  for (int slot = 0; slot < 8 && !character; ++slot)
    character = entity->GetCharacter(slot);
  if (m_pRightHandMannequin &&
      (m_pRightHandMannequin->entityId != entity->GetId() ||
       m_pRightHandMannequin->character != character))
    ResetRightHandMannequin();
  if (!character) return;
  if (!m_pRightHandMannequin)
  {
    IMannequin& mannequin = gEnv->pGameFramework->GetMannequinInterface();
    IAnimationDatabaseManager& db = mannequin.GetAnimationDatabaseManager();
    const SControllerDef* def = db.LoadControllerDef(
        "Animations/Mannequin/Hands/Right/RightHandControllerDefinition.xml");
    const IAnimationDatabase* adb = db.Load("Animations/Mannequin/Hands/Right/RightHand.adb");
    if (!def || !adb) return;
    const TagID scope = def->m_scopeContexts.Find("RightHandCharacter");
    const FragmentID fragment = def->m_fragmentIDs.Find("Grip");
    if (scope == TAG_ID_INVALID || fragment == FRAGMENT_ID_INVALID) return;
    SRightHandMannequin* state = new SRightHandMannequin();
    state->entityId = entity->GetId();
    state->character = character;
    state->context = new SAnimationContext(*def);
    state->controller = mannequin.CreateActionController(entity, *state->context);
    if (!state->controller) { delete state; return; }
    state->controller->SetScopeContext(scope, *entity, character, adb);
    state->action = new TAction<SAnimationContext>(0, fragment);
    state->controller->Queue(*state->action);
    m_pRightHandMannequin = state;
  }
  m_pRightHandMannequin->controller->Update(frameTime);
  character->GetISkeletonAnim()->SetDesiredMotionParam(
      eMotionParamID_BlendWeight, clamp_tpl(grip, 0.0f, 1.0f), 0.0f);
}

CPlayerComponent::~CPlayerComponent() {
  ResetLeftHandMannequin();
  ResetRightHandMannequin();
}

// 输出实体骨骼关节信息（调试用）
void CPlayerComponent::DumpEntitySkeletonJoints(const char *entityName) {
  CryLogAlways("========== SKELETON JOINTS BEGIN: %s ==========", entityName);

  IEntity *pEntity = gEnv->pEntitySystem->FindEntityByName(entityName);
  if (!pEntity) {
    CryLogAlways("[JOINTS] Entity '%s' not found!", entityName);
    CryLogAlways("========== SKELETON JOINTS END: %s ==========", entityName);
    return;
  }

  // 尝试在所有槽位查找角色实例
  ICharacterInstance *pChar = nullptr;
  int foundSlot = -1;
  for (int slot = 0; slot < 16; ++slot) {
    pChar = pEntity->GetCharacter(slot);
    if (pChar) {
      foundSlot = slot;
      break;
    }
  }

  if (!pChar) {
    CryLogAlways("[JOINTS] Entity '%s' has no character instance (no skeleton)",
                 entityName);
    CryLogAlways("========== SKELETON JOINTS END: %s ==========", entityName);
    return;
  }

  IDefaultSkeleton &skeleton = pChar->GetIDefaultSkeleton();
  const int jointCount = skeleton.GetJointCount();

  CryLogAlways("[JOINTS] Entity '%s' found in slot %d, joint count: %d",
               entityName, foundSlot, jointCount);
  CryLogAlways(
      "[JOINTS] --------------------------------------------------------");
  CryLogAlways("[JOINTS] ID  | Parent | Joint Name");
  CryLogAlways(
      "[JOINTS] --------------------------------------------------------");

  for (int i = 0; i < jointCount; ++i) {
    const char *jointName = skeleton.GetJointNameByID(i);
    int parentId = skeleton.GetJointParentIDByID(i);
    const char *parentName =
        (parentId >= 0) ? skeleton.GetJointNameByID(parentId) : "(root)";

    CryLogAlways("[JOINTS] %3d | %3d    | %s (parent: %s)", i, parentId,
                 jointName ? jointName : "(null)", parentName);
  }

  CryLogAlways(
      "[JOINTS] --------------------------------------------------------");
  CryLogAlways("========== SKELETON JOINTS END: %s ==========", entityName);
}

void CPlayerComponent::InitializeLocalPlayer()

{
  if (m_localPlayerInitialized)
    return;

  // BecomeLocalPlayer can arrive before the level has finished loading (the
  // supplied Sandbox log shows exactly this ordering). Do not latch setup or
  // create placeholder hands until the actual level entities are available.
  IEntitySystem *pEntitySystem = gEnv->pEntitySystem;
  if (!pEntitySystem ||
      !pEntitySystem->FindEntityByName("Camera_Player") ||
      !pEntitySystem->FindEntityByName("LeftController-1") ||
      !pEntitySystem->FindEntityByName("RightController-1") ||
      !pEntitySystem->FindEntityByName("LeftHand-1") ||
      !pEntitySystem->FindEntityByName("RightHand-1") ||
      !pEntitySystem->FindEntityByName("Body_Player")) {
    if (!m_localInitDeferredLogged) {
      CryLogAlways("Player setup deferred until Camera_Player and both "
                   "controller entities are loaded.");
      m_localInitDeferredLogged = true;
    }
    return;
  }

  // 强制关闭引擎原生日志（如果你希望一开始引擎的黄色日志也不显示，可以取消注释以下代码）
  /*
  if (auto *pCVar = gEnv->pConsole->GetCVar("con_display_last_messages"))
    pCVar->Set(0);
  if (auto *pCVar = gEnv->pConsole->GetCVar("con_display_last_messages_max"))
    pCVar->Set(0);
  */

  // 找到 VR Camera 实体
  IEntity *pCameraEntity =
      gEnv->pEntitySystem->FindEntityByName("Camera_Player");
  if (!pCameraEntity) {
    CryWarning(VALIDATOR_MODULE_GAME, VALIDATOR_ERROR,
               "Camera_Player entity not found in scene - VR camera may not "
               "work correctly");
  } else {
    if (gEnv->IsEditor()) {
      // Sandbox's player physics transform is not a reliable camera parent.
      // Start the player at the Demo spawn and let the VR camera follow it in
      // world space. Use the same fixed rig height as standalone and center
      // the camera pivot on the player axis.
      const Vec3 sandboxPlayerSpawn(525.0f, 535.0f, 33.0f);
      const Matrix34 authoredCameraTM = pCameraEntity->GetWorldTM();

      const Matrix34 playerTM = Matrix34::Create(
          Vec3(1.0f), Quat::CreateIdentity(), sandboxPlayerSpawn);
      m_pEntity->SetWorldTM(playerTM);
      if (IPhysicalEntity *pPhysicalEntity = m_pEntity->GetPhysicalEntity()) {
        pe_params_pos physicsPosition;
        physicsPosition.pos = playerTM.GetTranslation();
        physicsPosition.q = Quat(playerTM);
        pPhysicalEntity->SetParams(&physicsPosition);
      }

      // Keep the camera centered over the player horizontally so its pivot
      // matches the controller/body-yaw pivot. The Roomscale camera applies
      // HMD translation on top of the same 1.6 m rig offset as standalone.
      m_sandboxCameraOffset = Vec3(0.0f, 0.0f, 1.6f);
      m_sandboxCameraFollowActive = true;
      if (pCameraEntity->GetParent())
        pCameraEntity->DetachThis(IEntity::ATTACHMENT_KEEP_TRANSFORMATION);
      Matrix34 cameraTM = authoredCameraTM;
      cameraTM.SetTranslation(sandboxPlayerSpawn + m_sandboxCameraOffset);
      pCameraEntity->SetWorldTM(cameraTM);
    } else {
      m_pEntity->AttachChild(pCameraEntity);
      pCameraEntity->SetPos(Vec3(0, 0, 1.6f));
      pCameraEntity->SetRotation(IDENTITY);
    }

    Cry::DefaultComponents::CCameraComponent *pCameraComponent =
        pCameraEntity->GetComponent<Cry::DefaultComponents::CCameraComponent>();
    if (!pCameraComponent) {
      CryWarning(VALIDATOR_MODULE_GAME, VALIDATOR_WARNING,
                 "Camera_Player entity found but has no CCameraComponent");
    } else {
      CryLog("Found Camera_Player RoomScale VR camera entity");
    }
  }

  // 创建或获取音频监听器组件
  m_pAudioListenerComponent = m_pEntity->GetOrCreateComponent<
      Cry::Audio::DefaultComponents::CListenerComponent>();

  // 获取输入组件
  m_pInputComponent =
      m_pEntity
          ->GetOrCreateComponent<Cry::DefaultComponents::CInputComponent>();
  if (!m_pInputComponent) {
    CryWarning(VALIDATOR_MODULE_GAME, VALIDATOR_ERROR,
               "Failed to create or get InputComponent on player entity");
    return;
  }

  m_playerUI.Initialize(m_pInputComponent);
  m_vrInput.Initialize(m_pInputComponent,
                       [this](int inputFlag, int activationMode) {
                         HandleInputFlagChange(static_cast<EInputFlag>(inputFlag),
                                               static_cast<EActionActivationMode>(activationMode));
                       },
                       static_cast<int>(EInputFlag::MoveLeft),
                       static_cast<int>(EInputFlag::MoveRight),
                       static_cast<int>(EInputFlag::MoveForward),
                       static_cast<int>(EInputFlag::MoveBack));

  // === 输出骨骼关节信息 ===
  DumpEntitySkeletonJoints("LeftController-1");
  DumpEntitySkeletonJoints("RightController-1");
  DumpEntitySkeletonJoints("LeftHand-1");
  DumpEntitySkeletonJoints("RightHand-1");
  DumpEntitySkeletonJoints("Body_Player");

  // Temporarily disabled for VR stability A/B: this diagnostic-only action
  // map is not used by normal player movement or interaction.

  // 鼠标旋转（VR模式下忽略）
  m_pInputComponent->RegisterAction("player", "mouse_rotateyaw",
                                    [this](int activationMode, float value) {
                                      if (!m_vrInput.IsHMDActive()) {
                                        m_mouseDeltaRotation.x -= value;
                                      }
                                    });
  m_pInputComponent->BindAction("player", "mouse_rotateyaw", eAID_KeyboardMouse,
                                EKeyId::eKI_MouseX);

  m_pInputComponent->RegisterAction("player", "mouse_rotatepitch",
                                    [this](int activationMode, float value) {
                                      if (!m_vrInput.IsHMDActive()) {
                                        m_mouseDeltaRotation.y -= value;
                                      }
                                    });
  m_pInputComponent->BindAction("player", "mouse_rotatepitch",
                                eAID_KeyboardMouse, EKeyId::eKI_MouseY);

  // VR 跳跃 (右手柄 A 键) - 通过轮Polling实现，见 ProcessEvent
  // 键盘跳跃 (空格键)
  m_pInputComponent->RegisterAction(
      "player", "jump", [this](int activationMode, float value) {
        if (activationMode == eAAM_OnPress) {
          HandleInputFlagChange(EInputFlag::Jump, eAAM_OnPress);
        }
      });
  m_pInputComponent->BindAction("player", "jump", eAID_KeyboardMouse,
                                EKeyId::eKI_Space);

  // VR 跳跃绑定（OpenVR 右手触控板点击）
  // 移除不可用设备枚举绑定，改为在更新中轮询
  // m_pInputComponent->BindAction("player", "jump", eAID_OpenVR,
  // EKeyId::eKI_Motion_OpenVR_TouchPadBtn);

  // Controller tracking poses and the calibration offset are player-local.
  {
    IEntitySystem *pES = gEnv->pEntitySystem;
    IEntity *pLeftCtrl = pES->FindEntityByName("LeftController-1");
    IEntity *pRightCtrl = pES->FindEntityByName("RightController-1");
    m_pLeftHandEntity = pES->FindEntityByName("LeftHand-1");
    m_pRightHandEntity = pES->FindEntityByName("RightHand-1");
    if (pLeftCtrl) {
      m_pEntity->AttachChild(pLeftCtrl);
      pLeftCtrl->SetPos(ZERO);
      pLeftCtrl->SetRotation(IDENTITY);
    }
    if (pRightCtrl) {
      m_pEntity->AttachChild(pRightCtrl);
      pRightCtrl->SetPos(ZERO);
      pRightCtrl->SetRotation(IDENTITY);
    }
  }
  m_localPlayerInitialized = true;
  m_localInitDeferredLogged = false;
  CryLogAlways("Player scene bindings initialized after level entities loaded.");
}

Cry::Entity::EventFlags CPlayerComponent::GetEventMask() const {
  return Cry::Entity::EEvent::BecomeLocalPlayer | Cry::Entity::EEvent::Update |
         Cry::Entity::EEvent::Reset;
}

void CPlayerComponent::ProcessEvent(const SEntityEvent &event) {
  switch (event.event) {
  case Cry::Entity::EEvent::BecomeLocalPlayer:
    CryLogAlways("CPlayerComponent received BecomeLocalPlayer for entity '%s' (id=%u)",
                 m_pEntity->GetName(), m_pEntity->GetId());
    InitializeLocalPlayer();
    break;

  case Cry::Entity::EEvent::Update: {
    // Sandbox does not always deliver BecomeLocalPlayer through the same
    // network path as standalone. Initialize the editor's local test player
    // once from its first gameplay update so camera and hand bindings exist
    // before their per-frame tracking updates.
    if (!m_localPlayerInitialized &&
        (IsLocalClient() || (gEnv && gEnv->IsEditor()))) {
      InitializeLocalPlayer();
    }

    // 动态检测控制器映射（基于 OpenVR 控制器角色 API）
    // 每帧检测，允许在断开/重连或角色改变时实时更新
    m_vrInput.UpdateOpenVRControllerMapping();

    const float frameTime = event.fParam[0];


    const float moveSpeed = 6.5f;
    const float deadZone = 0.2f;
    const bool applyMovement = true;

    // Read controller input (prefer HMD controller)
    Vec2 controllerInput = ZERO;
    Vec2 rightStickInput = ZERO;
    const bool hmdActive = m_vrInput.IsHMDActive();
    if (hmdActive) {
      // 标准VR控制方案：左手移动，右手转向
      controllerInput = m_vrInput.GetLeftControllerStickInput();  // 左手控制移动
      rightStickInput = m_vrInput.GetRightControllerStickInput(); // 右手控制转向

      // 跳跃使用右控制器 A 键（仅此触发）
      IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
      IHmdDevice *pHmdDevice =
          pHmdManager ? pHmdManager->GetHmdDevice() : nullptr;
      const IHmdController *pController =
          pHmdDevice ? pHmdDevice->GetController() : nullptr;
      static bool wasJumpPressed = false;
      bool isJumpPressed = false;
      if (pController && m_vrInput.IsControllerMappingInitialized()) {
        if (pController->IsConnected(m_vrInput.GetRightHandController())) {
          // 仅检测 A 按键
          isJumpPressed = pController->IsButtonPressed(m_vrInput.GetRightHandController(),
                                                       eKI_Motion_OpenVR_A);
        }
      }
      if (isJumpPressed && !wasJumpPressed) {
        m_inputFlags |= EInputFlag::Jump;
        CryLogAlways("VR Jump pressed: Right A");
      }
      wasJumpPressed = isJumpPressed;
    } else { /*DBG Keyboard*/
    }

    // Local movement (x = right, y = forward)
    Vec3 localMove = ZERO;
    if (controllerInput.GetLength() > deadZone) {
      Vec2 normalized = controllerInput.GetNormalized();
      localMove.x = normalized.x * moveSpeed * frameTime;
      localMove.y = normalized.y * moveSpeed * frameTime;
    } else if (!hmdActive) {
      if (m_inputFlags & EInputFlag::MoveLeft)
        localMove.x -= moveSpeed * frameTime;
      if (m_inputFlags & EInputFlag::MoveRight)
        localMove.x += moveSpeed * frameTime;
      if (m_inputFlags & EInputFlag::MoveForward)
        localMove.y += moveSpeed * frameTime;
      if (m_inputFlags & EInputFlag::MoveBack)
        localMove.y -= moveSpeed * frameTime;
    }

    // Determine yaw: prefer HMD head pose, fallback to Camera_Player entity
    IEntity *pCameraEntity =
        gEnv->pEntitySystem->FindEntityByName("Camera_Player");
    Vec3 camForward = Vec3(0, 1, 0);
    float yaw = 0.0f;
    if (hmdActive) {
      IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
      if (pHmdManager) {
        IHmdDevice *pHmdDevice = pHmdManager->GetHmdDevice();
        if (pHmdDevice) {
          const HmdTrackingState &ts = pHmdDevice->GetLocalTrackingState();
          if (ts.statusFlags & eHmdStatus_OrientationTracked) {
            const Quat headQ = ts.pose.orientation;
            camForward = headQ * Vec3(0.f, 1.f, 0.f);
            camForward.z = 0.f;
            camForward.NormalizeSafe();
            // Smooth yaw a bit to avoid jitter and make direction changes feel
            // natural
            float targetYaw = -atan2f(
                camForward.x,
                camForward.y); // invert sign to match control expectation
            const float smoothFactor = 0.25f; // 0..1, higher = snappier
            yaw = targetYaw * smoothFactor + m_prevYaw * (1.0f - smoothFactor);
            m_prevYaw = yaw;
            /*DBG HMD yaw*/
          } else {
            CryLogAlways(
                "DBG HMD active but orientation not tracked (statusFlags=0x%X)",
                ts.statusFlags);
          }
        }
      }
    }

    if (yaw == 0.0f && pCameraEntity) {
      Matrix34 camTM = pCameraEntity->GetWorldTM();
      camForward = camTM.TransformVector(Vec3(0.f, 1.f, 0.f));
      camForward.z = 0.f;
      camForward.NormalizeSafe();
      yaw = -atan2f(camForward.x,
                    camForward.y); // invert sign for fallback as well
                                   /*DBG Fallback yaw*/
    }

    // Apply body yaw from right stick turning to overall yaw
    const float turnDeadzone = 0.2f;
    const float turnRate = 1.5f; // radians per second at full deflection
    const float bodyYawSmoothFactor = 0.20f; // 平滑因子，越小越平滑（0~1）

    float deltaYaw = 0.0f;
    if (fabsf(rightStickInput.x) > turnDeadzone) {
      // Invert the deltaYaw to fix reversed turning
      deltaYaw = -rightStickInput.x * turnRate * frameTime;
      m_targetBodyYaw += deltaYaw;
    }

    // 平滑插值 bodyYaw 到目标值
    float smoothedDeltaYaw =
        (m_targetBodyYaw - m_bodyYaw) * bodyYawSmoothFactor;
    m_bodyYaw += smoothedDeltaYaw;

    // Combined yaw = HMD yaw + body yaw
    float combinedYaw = yaw + m_bodyYaw;
    // Compute world move from facing only
    Quat yawQuat = Quat::CreateRotationZ(combinedYaw);

    // Apply body yaw to the active gameplay camera in both standalone and
    // Sandbox game mode. The editor view is only affected while this component
    // is processing gameplay updates.
    if (smoothedDeltaYaw != 0.0f && pCameraEntity) {
      const Quat camRot = pCameraEntity->GetRotation();
      pCameraEntity->SetRotation(
          Quat::CreateRotationZ(smoothedDeltaYaw) * camRot);
    }

    // Quick axis inversion toggles for testing (flip if controls feel reversed)
    const bool invertMoveX = false; // set true to invert strafing
    const bool invertMoveY =
        false; // set true to invert forward/back to match HMD orientation
    Vec3 adjustedLocalMove =
        Vec3(invertMoveX ? -localMove.x : localMove.x,
             invertMoveY ? -localMove.y : localMove.y, 0.0f);
    /*DBG Invert flags*/
    Vec3 worldMove = yawQuat * adjustedLocalMove;

    // Compute velocity for physics (worldMove is displacement per frame,
    // convert to velocity)
    Vec3 velocity = ZERO;
    if (frameTime > 0.0f) {
      velocity = worldMove / frameTime;
    }

    // Debug draw: draw camera forward (green) and worldMove (red)
    /*DBG Aux draw disabled*/

    // Before applying, log current position
    // Vec3 beforePos = m_pEntity->GetWorldPos();
    // CryLogAlways("DBG beforePos=(%.3f,%.3f,%.3f) local=(%.3f,%.3f)
    // world=(%.3f,%.3f,%.3f)", beforePos.x, beforePos.y, beforePos.z,
    // localMove.x, localMove.y, worldMove.x, worldMove.y, worldMove.z);

    // Apply movement via physics - use velocity, not displacement
    // Always send velocity to physics (including zero) so player stops when no
    // input
    {
      IPhysicalEntity *pPhys = m_pEntity->GetPhysicalEntity();
      if (pPhys) {
        pe_action_move moveAct;
        moveAct.dir =
            velocity; // pe_action_move expects velocity, not displacement

        // Handle jumping
        if (m_inputFlags & EInputFlag::Jump) {
          pe_status_living living_status;
          const bool onGround =
              pPhys->GetStatus(&living_status) && living_status.bFlying == 0;
          if (onGround) {
            // 使用物理冲量实现跳跃，适配 PE_LIVING
            pe_action_impulse jumpImpulse;
            jumpImpulse.iApplyTime = 0; // 立即应用
            jumpImpulse.impulse =
                Vec3(0.f, 0.f, 120.0f); // 冲量大小可调（原值90.0f，现加倍）
            jumpImpulse.partid = -1;    // 整体
            pPhys->Action(&jumpImpulse);
          }
          // Reset the jump flag regardless,让按键一次只触发一次
          m_inputFlags &= ~CEnumFlags<EInputFlag>(EInputFlag::Jump);
        } else {
          // 保留原逻辑：不跳跃
          moveAct.iJump = 0;
        }

        pPhys->Action(&moveAct);
      } else if (applyMovement && !worldMove.IsZero()) {
        Matrix34 playerTM = m_pEntity->GetWorldTM();
        playerTM.AddTranslation(worldMove);
        m_pEntity->SetWorldTM(playerTM);
      }

      // In Sandbox, drive the room-scale camera explicitly from the player's
      // current world position. This avoids relying on editor physics to
      // propagate a parent transform to the active camera component.
      if (m_sandboxCameraFollowActive && gEnv->IsEditor()) {
        if (IEntity *pSandboxCamera =
                gEnv->pEntitySystem->FindEntityByName("Camera_Player")) {
          Matrix34 cameraTM = pSandboxCamera->GetWorldTM();
          const Quat bodyYaw = Quat::CreateRotationZ(m_bodyYaw);
          cameraTM.SetTranslation(m_pEntity->GetWorldPos() +
                                  bodyYaw * m_sandboxCameraOffset);
          pSandboxCamera->SetWorldTM(cameraTM);
        }
      }

      // Immediately check if position updated
      // Vec3 afterPos = m_pEntity->GetWorldPos();
      // CryLogAlways("DBG afterPos=(%.3f,%.3f,%.3f)", afterPos.x, afterPos.y,
      // afterPos.z);

      // Standalone camera follows through the player hierarchy; Sandbox
      // camera follow is applied explicitly above.
    }
    m_playerUI.Update(frameTime);
    // === VR 手柄可视化，同步到玩家子实体（OpenVR） ===
    if (hmdActive) {
      IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
      IHmdDevice *pHmdDevice =
          pHmdManager ? pHmdManager->GetHmdDevice() : nullptr;
      const IHmdController *pController =
          pHmdDevice ? pHmdDevice->GetController() : nullptr;
      if (pController) {
        IEntity *pLeftCtrl =
            gEnv->pEntitySystem->FindEntityByName("LeftController-1");
        IEntity *pRightCtrl =
            gEnv->pEntitySystem->FindEntityByName("RightController-1");
        if (!pLeftCtrl) { /* suppressed */
        }
        if (!pRightCtrl) { /* suppressed */
        }

        // 信任推理分配好的映射读取追踪数据
        bool bLeftValid = m_vrInput.IsControllerMappingInitialized() &&
                          pController->IsConnected(m_vrInput.GetLeftHandController());
        bool bRightValid = m_vrInput.IsControllerMappingInitialized() &&
                           pController->IsConnected(m_vrInput.GetRightHandController());

        HmdTrackingState leftTS =
            bLeftValid
                ? pController->GetLocalTrackingState(m_vrInput.GetLeftHandController())
                : HmdTrackingState();
        if (!bLeftValid || !(leftTS.statusFlags & eHmdStatus_PositionTracked)) {
          leftTS.statusFlags = 0;                           // 强制标记为未追踪
          leftTS.pose.position = Vec3(0.0f, 0.0f, -100.0f); // 移到地下隐藏
        }

        HmdTrackingState rightTS =
            bRightValid
                ? pController->GetLocalTrackingState(m_vrInput.GetRightHandController())
                : HmdTrackingState();
        if (!bRightValid ||
            !(rightTS.statusFlags & eHmdStatus_PositionTracked)) {
          rightTS.statusFlags = 0;                           // 强制标记为未追踪
          rightTS.pose.position = Vec3(0.0f, 0.0f, -100.0f); // 移到地下隐藏
        }
        const Vec3 visOffset = Vec3(0.02f, -0.02f, 1.56f);
        const Quat bodyYawQ = Quat::CreateRotationZ(m_bodyYaw);
        if (pLeftCtrl) {
          if (leftTS.statusFlags & eHmdStatus_PositionTracked) {
            pLeftCtrl->SetPos(bodyYawQ * (leftTS.pose.position + visOffset));
          }
          if (leftTS.statusFlags & eHmdStatus_OrientationTracked) {
            pLeftCtrl->SetRotation(bodyYawQ * leftTS.pose.orientation);
          }
        }

        if (pRightCtrl) {
          if (rightTS.statusFlags & eHmdStatus_PositionTracked) {
            pRightCtrl->SetPos(bodyYawQ * (rightTS.pose.position + visOffset));
          }
          if (rightTS.statusFlags & eHmdStatus_OrientationTracked) {
            pRightCtrl->SetRotation(bodyYawQ * rightTS.pose.orientation);
          }
        }

        // Copy the final controller world transform so lost-tracking fallback
        // behavior is shared exactly with the controller visuals.
        if (m_pLeftHandEntity && pLeftCtrl)
          m_pLeftHandEntity->SetWorldTM(pLeftCtrl->GetWorldTM());
        if (m_pRightHandEntity && pRightCtrl)
          m_pRightHandEntity->SetWorldTM(pRightCtrl->GetWorldTM());

        const bool showHumanHands = (m_handMode != EHandMode::ControllerGrip);

        if (m_pLeftHandEntity)
          m_pLeftHandEntity->Hide(!showHumanHands);
        if (m_pRightHandEntity)
          m_pRightHandEntity->Hide(!showHumanHands);
        if (pLeftCtrl)
          pLeftCtrl->Hide(showHumanHands);
        if (pRightCtrl)
          pRightCtrl->Hide(showHumanHands);

        // === VR Controller Interaction（行业标准：Kinematic Follow + 历史速度投掷）===
        auto handleControllerInteraction = [&](IEntity* pCtrl, EHmdController ctrlId,
                                               const HmdTrackingState& ts, bool isLeftHand,
                                               Vec3& hitPoint, bool& hasHit,
                                               bool& handHitEntity33) {
          handHitEntity33 = m_vrHands.UpdateGrabAndRay(pCtrl, ctrlId, ts, pController, isLeftHand, hitPoint, hasHit);
        };
        bool leftHit = false;
        bool rightHit = false;
        bool leftHasHit = false;
        bool rightHasHit = false;
        Vec3 leftPoint = ZERO;
        Vec3 rightPoint = ZERO;
        handleControllerInteraction(pLeftCtrl, m_vrInput.GetLeftHandController(), leftTS, true, leftPoint, leftHasHit, leftHit);
        handleControllerInteraction(pRightCtrl, m_vrInput.GetRightHandController(), rightTS, false, rightPoint, rightHasHit, rightHit);

        m_vrUIInteractor.UpdateVisibility(leftHit, rightHit);

        // === 关节动画控制 (A/B: Mannequin Grip, C: OpenVR Hand Skeleton) ===
        // Re-read m_handMode after UI interaction so a C->A switch in this frame
        // does not immediately respawn the debug cubes that ClearDebugCubes() just removed.
        const bool useOpenVRSkeleton = (m_handMode == EHandMode::HandOpenVRSkeleton);
        const bool leftSkelApplied = useOpenVRSkeleton && m_vrAnimator.UpdateHandSkeleton(m_pLeftHandEntity, true, pHmdDevice);
        if (bLeftValid && pController && !leftSkelApplied)
          UpdateLeftHandMannequin(frameTime, pController->GetGripValue(m_vrInput.GetLeftHandController()));
        if (bLeftValid) {
          m_vrAnimator.UpdateHandAnimation(pLeftCtrl, m_vrInput.GetLeftHandController(), frameTime, true, pController);
        }
        const bool rightSkelApplied = useOpenVRSkeleton && m_vrAnimator.UpdateHandSkeleton(m_pRightHandEntity, false, pHmdDevice);
        if (bRightValid && pController && !rightSkelApplied)
          UpdateRightHandMannequin(frameTime, pController->GetGripValue(m_vrInput.GetRightHandController()));
        if (bRightValid) {
          m_vrAnimator.UpdateHandAnimation(pRightCtrl, m_vrInput.GetRightHandController(), frameTime, false, pController);
        }
        // === Body_Player 实体位置和旋转跟随 HMD ===
        // Body_Player 是独立实体（非玩家子实体），使用世界坐标
        IEntity *pBodyPlayer =
            gEnv->pEntitySystem->FindEntityByName("Body_Player");
        if (pBodyPlayer) {
          // 获取 HMD 位置和旋转
          IHmdManager *pHmdMgr = gEnv->pSystem->GetHmdManager();
          IHmdDevice *pHmdDev = pHmdMgr ? pHmdMgr->GetHmdDevice() : nullptr;

          if (pHmdDev) {
            const HmdTrackingState &hmdTS = pHmdDev->GetLocalTrackingState();
            const Quat bodyYawQ = Quat::CreateRotationZ(m_bodyYaw);

            // 获取玩家世界位置作为基准
            Vec3 playerWorldPos = m_pEntity->GetWorldPos();

            // 实体位置跟随 HMD（使用世界坐标）
            if (hmdTS.statusFlags & eHmdStatus_PositionTracked) {
              Vec3 hmdPos = hmdTS.pose.position;
              // 基础偏移（可调参数，用于调试）
              const Vec3 bodyOffset =
                  Vec3(0.0f, 0.0f, 0.0f); // 请不要删除，保留供调试

              // HMD 局部位置应用 bodyYaw 旋转
              Vec3 rotatedHmdPos = bodyYawQ * hmdPos;

              // 转换为世界坐标：玩家世界位置 + 旋转后的 HMD 位置 + 偏移
              Vec3 worldPos = playerWorldPos + rotatedHmdPos + bodyOffset;

              // 设置实体世界位置
              pBodyPlayer->SetPos(worldPos);
            }

            // 实体旋转：跟随 HMD 朝向 + 控制器驱动的 bodyYaw（水平叠加）
            {
              // 从 HMD 姿态提取水平朝向
              Vec3 camForwardH = (hmdTS.pose.orientation * Vec3(0.f, 1.f, 0.f));
              camForwardH.z = 0.f;
              camForwardH.NormalizeSafe();
              float hmdYaw = 0.0f;
              if (!camForwardH.IsZero()) {
                hmdYaw = -atan2f(camForwardH.x,
                                 camForwardH.y); // 与上文一致的符号约定
              }
              // 叠加控制器驱动的 bodyYaw
              float combinedYawForBody = hmdYaw + m_bodyYaw;
              Quat combinedYawQ = Quat::CreateRotationZ(combinedYawForBody);
              pBodyPlayer->SetRotation(combinedYawQ);
            }
          }

          // 不再通过 root 关节偏移，因为实体已经正确定位
          // 如果需要额外的关节动画（如身体倾斜），可以在这里添加
        }
      }
    }

    // Temporarily disabled for VR stability A/B. Normal gameplay controller
    // polling above remains enabled; this block only emits VRTEST diagnostics.
  } break;

  case Cry::Entity::EEvent::Reset:
    m_isAlive = event.nParam[0] != 0;
    ResetLeftHandMannequin();
    ResetRightHandMannequin();
    m_vrUIInteractor.Reset();
    m_vrHands.Reset();
    m_vrAnimator.ClearDebugCubes();
    m_localPlayerInitialized = false;
    m_pLeftHandEntity = nullptr;
    m_pRightHandEntity = nullptr;
    CryLogAlways("[VRUI] Player reset: Flash cache and VR hand states cleared");
    break;
  }
}

// 其余函数保持不变...
bool CPlayerComponent::NetSerialize(TSerialize ser, EEntityAspects aspect,
                                    uint8 profile, int flags) {
  if (aspect == InputAspect) {
    ser.BeginGroup("PlayerInput");

    const CEnumFlags<EInputFlag> prevInputFlags = m_inputFlags;

    ser.Value("m_inputFlags", m_inputFlags.UnderlyingValue(), 'ui8');

    if (ser.IsReading()) {
      const CEnumFlags<EInputFlag> changedKeys = prevInputFlags ^ m_inputFlags;

      const CEnumFlags<EInputFlag> pressedKeys = changedKeys & prevInputFlags;
      if (!pressedKeys.IsEmpty()) {
        HandleInputFlagChange(pressedKeys, eAAM_OnPress);
      }

      const CEnumFlags<EInputFlag> releasedKeys = changedKeys & prevInputFlags;
      if (!releasedKeys.IsEmpty()) {
        HandleInputFlagChange(pressedKeys, eAAM_OnRelease);
      }
    }

    ser.EndGroup();
  }

  return true;
}

void CPlayerComponent::OnReadyForGameplayOnServer() {
  CRY_ASSERT(gEnv->bServer,
             "This function should only be called on the server!");

  Vec3 playerScale = Vec3(1.f);
  Quat playerRotation = IDENTITY;

  // Position the player in the center of the map
  // 改为固定生成点
  const Vec3 playerPosition = Vec3(525.f, 535.f, 33.f);

  const Matrix34 newTransform =
      Matrix34::Create(playerScale, playerRotation, playerPosition);

  Revive(newTransform);

  // Invoke the RemoteReviveOnClient function on all remote clients, to ensure
  // that Revive is called across the network
  SRmi<RMI_WRAP(&CPlayerComponent::RemoteReviveOnClient)>::InvokeOnOtherClients(
      this, RemoteReviveParams{playerPosition, playerRotation});

  // Go through all other players, and send the RemoteReviveOnClient on their
  // instances to the new player that is ready for gameplay
  const int channelId = m_pEntity->GetNetEntity()->GetChannelId();
  CGamePlugin::GetInstance()->IterateOverPlayers([this, channelId](
                                                     CPlayerComponent &player) {
    // Don't send the event for the player itself (handled in the
    // RemoteReviveOnClient event above sent to all clients)
    if (player.GetEntityId() == GetEntityId())
      return;

    // Only send the Revive event to players that have already respawned on the
    // server
    if (!player.m_isAlive)
      return;

    // Revive this player on the new player's machine, on the location the
    // existing player was currently at
    const QuatT currentOrientation = QuatT(player.GetEntity()->GetWorldTM());
    SRmi<RMI_WRAP(&CPlayerComponent::RemoteReviveOnClient)>::InvokeOnClient(
        &player, RemoteReviveParams{currentOrientation.t, currentOrientation.q},
        channelId);
  });
}

bool CPlayerComponent::RemoteReviveOnClient(RemoteReviveParams &&params,
                                            INetChannel *pNetChannel) {
  // Call the Revive function on this client
  Revive(Matrix34::Create(Vec3(1.f), params.rotation, params.position));

  return true;
}

void CPlayerComponent::Revive(const Matrix34 &transform) {
  m_isAlive = true;

  // Standalone uses the explicit gameplay spawn transform. In Sandbox, the
  // delayed scene binding sets the player root from Camera_Player's authored
  // transform after the level entities have loaded.
  if (!gEnv->IsEditor())
    m_pEntity->SetWorldTM(transform);

  // 复位身体朝向与相机旋转，使视角正对 +Y 轴
  m_bodyYaw = 0.0f;
  m_targetBodyYaw = 0.0f; // 同时重置平滑目标值
  if (gEnv && gEnv->pEntitySystem) {
    IEntity *pCameraEntity =
        gEnv->pEntitySystem->FindEntityByName("Camera_Player");
    if (pCameraEntity) {
      pCameraEntity->SetRotation(IDENTITY); // forward = (0,1,0)
    }
  }

  // Physicalize player as living entity (capsule)
  {
    SEntityPhysicalizeParams physParams;
    physParams.type = PE_LIVING;
    physParams.nSlot = -1;
    physParams.mass = 90.0f;
    // Setup player capsule dimensions
    pe_player_dimensions playerDim;
    playerDim.heightCollider = 1.1f; // height of collider from feet
    playerDim.groundContactEps = 0.02f;
    physParams.pPlayerDimensions = &playerDim;
    // Setup dynamics with higher inertia for smoother stop
    pe_player_dynamics playerDyn;
    playerDyn.kAirControl = 0.6f;
    playerDyn.kInertia =
        8.0f; // Higher inertia = faster deceleration when no input
    playerDyn.kInertiaAccel = 8.0f; // Higher = faster acceleration response
    playerDyn.maxVelGround = 7.0f;
    playerDyn.gravity = Vec3(0, 0, -9.81f);
    physParams.pPlayerDynamics = &playerDyn;
    m_pEntity->Physicalize(physParams);
  }

  // Reset input now that the player respawned
  m_inputFlags.Clear();
  NetMarkAspectsDirty(InputAspect);

  m_mouseDeltaRotation = ZERO;
}

void CPlayerComponent::OutputToUI(const char* text) { m_playerUI.OutputLog(text); }

void CPlayerComponent::HandleInputFlagChange(
    const CEnumFlags<EInputFlag> flags,
    const CEnumFlags<EActionActivationMode> activationMode,
    const EInputFlagType type) {
  switch (type) {
  case EInputFlagType::Hold: {
    if (activationMode == eAAM_OnRelease) {
      m_inputFlags &= ~flags;
    } else {
      m_inputFlags |= flags;
    }
  } break;
  case EInputFlagType::Toggle: {
    if (activationMode == eAAM_OnRelease) {
      // Toggle the bit(s)
      m_inputFlags ^= flags;
    }
  } break;
  }

  if (IsLocalClient()) {
    NetMarkAspectsDirty(InputAspect);
  }
}

