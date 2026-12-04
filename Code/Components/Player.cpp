// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
// player.cpp
#include "Player.h"
#include "GamePlugin.h"
#include "StdAfx.h"

#include <CryCore/StaticInstanceList.h>
#include <CryNetwork/Rmi.h>
#include <CryRenderer/IRenderAuxGeom.h>
#include <CryRenderer/IRenderer.h>
#include <CrySchematyc/Env/Elements/EnvComponent.h>

// 添加HMD相关头文件
#include <CrySystem/VR/IHMDDevice.h>
#include <CrySystem/VR/IHMDManager.h>
// 添加物理相关头文件
#include <CryPhysics/physinterface.h>
// 添加动画相关头文件（角色与骨骼接口）
#include <CryAnimation/IAnimationPoseModifier.h>
#include <CryAnimation/ICryAnimation.h>
#include <CryExtension/CryCreateClassInstance.h>

#include <DefaultComponents/Audio/ListenerComponent.h>
#include <DefaultComponents/Cameras/CameraComponent.h>
#include <DefaultComponents/Geometry/StaticMeshComponent.h>
#include <DefaultComponents/Input/InputComponent.h>

#include <CrySystem/Scaleform/IFlashUI.h>
#include <CrySystem/Scaleform/IFlashPlayer.h>
#include <Cry3DEngine/IMaterial.h>
#include <CryRenderer/IShader.h>
#include <CryRenderer/ITexture.h>

namespace {
static bool bFlipV = true;

static IFlashPlayer* FindFlashPlayerFromEntity(IEntity* pEntity) {
  if (!pEntity)
    return nullptr;

  IEntityRender* pEntityRender = pEntity->GetRenderInterface();
  if (!pEntityRender)
    return nullptr;

  for (int slot = 0; slot < pEntity->GetSlotCount(); ++slot) {
    IMaterial* pMaterial = pEntityRender->GetRenderMaterial(slot);
    if (!pMaterial)
      continue;

    for (int subIndex = -1; subIndex < pMaterial->GetSubMtlCount(); ++subIndex) {
      IMaterial* pSubMaterial = subIndex < 0 ? pMaterial : pMaterial->GetSafeSubMtl(subIndex);
      if (!pSubMaterial)
        continue;

      const SShaderItem& shaderItem = pSubMaterial->GetShaderItem();
      if (!shaderItem.m_pShaderResources)
        continue;

      for (int texSlot = 0; texSlot < EFTT_MAX; ++texSlot) {
        SEfResTexture* pTexture = shaderItem.m_pShaderResources->GetTexture((EEfResTextures)texSlot);
        IDynTextureSource* pDynTexSource = pTexture ? pTexture->m_Sampler.m_pDynTexSource : nullptr;
        IFlashPlayer* pFlashPlayer = pDynTexSource
            ? (IFlashPlayer*)pDynTexSource->GetSourceTemp(IDynTextureSource::DTS_I_FLASHPLAYER)
            : nullptr;
        if (pFlashPlayer) {
          CryLogAlways("[FlashFind] Found Flash player on entity '%s'", pEntity->GetName());
          return pFlashPlayer;
        }
      }
    }
  }

  CryLogAlways("[FlashFind] No Flash player found on entity '%s'", pEntity->GetName());
  return nullptr;
}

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
  // Mark the entity to be replicated over the network
  m_pEntity->GetNetEntity()->BindToNetwork();

  // Register the RemoteReviveOnClient function as a Remote Method Invocation
  // (RMI) that can be executed by the server on clients
  SRmi<RMI_WRAP(&CPlayerComponent::RemoteReviveOnClient)>::Register(
      this, eRAT_NoAttach, false, eNRT_ReliableOrdered);
}

CPlayerComponent::~CPlayerComponent() {
  if (m_fsCommandHandlerRegistered && m_pCachedFlashPlayer) {
    m_pCachedFlashPlayer->SetFSCommandHandler(nullptr);
    m_fsCommandHandlerRegistered = false;
  }
  if (gEnv->pLog && m_pLogCallback) {
    gEnv->pLog->RemoveCallback(m_pLogCallback);
    delete m_pLogCallback;
    m_pLogCallback = nullptr;
  }
}

void CPlayerComponent::HandleFSCommand(const char* pCommand, const char* pArgs, void* pUserData) {
  if (!pCommand || strcmp(pCommand, "ButtonPressed") != 0)
    return;

  const char* buttonName = pArgs ? pArgs : "";
  if (strcmp(buttonName, "TestButton1") == 0) {
    if (gEnv && gEnv->pConsole) {
      const bool consoleVisible = gEnv->pConsole->GetStatus();
      gEnv->pConsole->ShowConsole(!consoleVisible);
      CryLogAlways("[UIButton] TestButton1 pressed, console %s", consoleVisible ? "hidden" : "shown");
    }
    return;
  }

  CryLogAlways("[UIButton] ButtonPressed received for '%s'", buttonName);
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
      !pEntitySystem->FindEntityByName("Body_Player")) {
    if (!m_localInitDeferredLogged) {
      CryLogAlways("Player setup deferred until Camera_Player and both "
                   "controller entities are loaded.");
      m_localInitDeferredLogged = true;
    }
    return;
  }

  // 加载 UI
  if (gEnv->pFlashUI) {
    m_pHealthbarUI = gEnv->pFlashUI->GetUIElement("Healthbar");
    if (m_pHealthbarUI) {
      if (m_pHealthbarUI->GetInstances()->GetCount() > 0) {
        m_pHealthbarUI = m_pHealthbarUI->GetInstances()->Next();
      }
      m_pHealthbarUI->SetVisible(false);
      CryLog("Healthbar UI loaded (Hidden by default)");
    }

    m_pOutputUI = gEnv->pFlashUI->GetUIElement("Output");
    if (m_pOutputUI) {
      if (m_pOutputUI->GetInstances()->GetCount() > 0) {
        m_pOutputUI = m_pOutputUI->GetInstances()->Next();
      }
      m_pOutputUI->SetVisible(false); // 初始隐藏
      m_bLogUIActive = false;
      CryLogAlways("VR Debug Console Initialized (Hidden).");
    }
  }

  // 注册并立即挂载日志回调 (只有激活时才挂载)
  m_pLogCallback = new CPlayerLogCallback(this);
  if (gEnv->pLog && m_bLogUIActive) {
    gEnv->pLog->AddCallback(m_pLogCallback);
    CryLogAlways("Log callback created and attached.");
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

  // === 输出骨骼关节信息 ===
  DumpEntitySkeletonJoints("LeftController-1");
  DumpEntitySkeletonJoints("RightController-1");
  DumpEntitySkeletonJoints("Body_Player");

  // 注册键盘移动动作（备用）
  m_pInputComponent->RegisterAction(
      "player", "moveleft", [this](int activationMode, float value) {
        HandleInputFlagChange(EInputFlag::MoveLeft,
                              (EActionActivationMode)activationMode);
      });
  m_pInputComponent->BindAction("player", "moveleft", eAID_KeyboardMouse,
                                EKeyId::eKI_A);

  m_pInputComponent->RegisterAction(
      "player", "moveright", [this](int activationMode, float value) {
        HandleInputFlagChange(EInputFlag::MoveRight,
                              (EActionActivationMode)activationMode);
      });
  m_pInputComponent->BindAction("player", "moveright", eAID_KeyboardMouse,
                                EKeyId::eKI_D);

  m_pInputComponent->RegisterAction(
      "player", "moveforward", [this](int activationMode, float value) {
        HandleInputFlagChange(EInputFlag::MoveForward,
                              (EActionActivationMode)activationMode);
      });
  m_pInputComponent->BindAction("player", "moveforward", eAID_KeyboardMouse,
                                EKeyId::eKI_W);

  m_pInputComponent->RegisterAction(
      "player", "moveback", [this](int activationMode, float value) {
        HandleInputFlagChange(EInputFlag::MoveBack,
                              (EActionActivationMode)activationMode);
      });
  m_pInputComponent->BindAction("player", "moveback", eAID_KeyboardMouse,
                                EKeyId::eKI_S);

  // 打开控制台 (F1)
  m_pInputComponent->RegisterAction(
      "player", "open_console", [this](int activationMode, float value) {
        if (activationMode == eAAM_OnPress && gEnv && gEnv->pConsole) {
          gEnv->pConsole->ShowConsole(true);
        }
      });
  m_pInputComponent->BindAction("player", "open_console", eAID_KeyboardMouse,
                                EKeyId::eKI_F1);

  // 切换日志 UI 显示/隐藏 (F2)
  m_pInputComponent->RegisterAction(
      "player", "toggle_log_ui", [this](int activationMode, float value) {
        if (activationMode == eAAM_OnPress && m_pOutputUI) {
          m_bLogUIActive = !m_bLogUIActive;

          CryLogAlways("[UI Toggle] State: %s",
                       m_bLogUIActive ? "ACTIVE" : "INACTIVE");

          if (m_bLogUIActive) {

            m_pOutputUI->SetVisible(true);

            // 重新挂载日志钩子
            if (m_pLogCallback)
              gEnv->pLog->AddCallback(m_pLogCallback);

            if (m_pHealthbarUI)
              m_pHealthbarUI->SetVisible(true);

            // 恢复引擎日志显示
            if (auto *pCVar =
                    gEnv->pConsole->GetCVar("con_display_last_messages"))
              pCVar->Set(4);
            if (auto *pCVar =
                    gEnv->pConsole->GetCVar("con_display_last_messages_max"))
              pCVar->Set(5);
          } else {
            // 彻底拔掉日志钩子，断开所有联系
            if (m_pLogCallback)
              gEnv->pLog->RemoveCallback(m_pLogCallback);

            m_pOutputUI->SetVisible(false);

            if (m_pHealthbarUI)
              m_pHealthbarUI->SetVisible(false);

            // 强制关闭引擎原生日志
            if (auto *pCVar =
                    gEnv->pConsole->GetCVar("con_display_last_messages"))
              pCVar->Set(0);
            if (auto *pCVar =
                    gEnv->pConsole->GetCVar("con_display_last_messages_max"))
              pCVar->Set(0);
            if (auto *pCVar =
                    gEnv->pConsole->GetCVar("con_display_last_messages_time"))
              pCVar->Set(0);
            if (auto *pCVar = gEnv->pConsole->GetCVar("r_displayinfo"))
              pCVar->Set(0);

            gEnv->pConsole->ExecuteString("cls");
          }
        }
      });
  m_pInputComponent->BindAction("player", "toggle_log_ui", eAID_KeyboardMouse,
                                EKeyId::eKI_F2);

  // Temporarily disabled for VR stability A/B: this diagnostic-only action
  // map is not used by normal player movement or interaction.
#if 0
  // === VR 输入映射测试注册 ===
  m_pInputComponent->RegisterAction(
      "vrtest", "code001_touchpad_btn",
      [this](int activationMode, float value) {
        CryLogAlways("VRTEST code001 touchpad_btn act=%d val=%.3f",
                     activationMode, value);
      });
  m_pInputComponent->BindAction("vrtest", "code001_touchpad_btn",
                                eAID_KeyboardMouse,
                                EKeyId::eKI_Motion_OpenVR_TouchPadBtn);
  m_pInputComponent->RegisterAction(
      "vrtest", "code101_touchpad_x", [this](int activationMode, float value) {
        CryLogAlways("VRTEST code101 touchpad_x act=%d val=%.3f",
                     activationMode, value);
      });
  m_pInputComponent->BindAction("vrtest", "code101_touchpad_x",
                                eAID_KeyboardMouse,
                                EKeyId::eKI_Motion_OpenVR_TouchPad_X);
  m_pInputComponent->RegisterAction(
      "vrtest", "code102_touchpad_y", [this](int activationMode, float value) {
        CryLogAlways("VRTEST code102 touchpad_y act=%d val=%.3f",
                     activationMode, value);
      });
  m_pInputComponent->BindAction("vrtest", "code102_touchpad_y",
                                eAID_KeyboardMouse,
                                EKeyId::eKI_Motion_OpenVR_TouchPad_Y);
  m_pInputComponent->RegisterAction(
      "vrtest", "code201_trigger", [this](int activationMode, float value) {
        CryLogAlways("VRTEST code201 trigger act=%d val=%.3f", activationMode,
                     value);
      });
  m_pInputComponent->BindAction("vrtest", "code201_trigger", eAID_KeyboardMouse,
                                EKeyId::eKI_Motion_OpenVR_Trigger);
  m_pInputComponent->RegisterAction(
      "vrtest", "code302_system", [this](int activationMode, float value) {
        CryLogAlways("VRTEST code302 system act=%d val=%.3f", activationMode,
                     value);
      });
  m_pInputComponent->BindAction("vrtest", "code302_system", eAID_KeyboardMouse,
                                EKeyId::eKI_Motion_OpenVR_System);
  m_pInputComponent->RegisterAction(
      "vrtest", "code303_grip", [this](int activationMode, float value) {
        CryLogAlways("VRTEST code303 grip act=%d val=%.3f", activationMode,
                     value);
      });
  m_pInputComponent->BindAction("vrtest", "code303_grip", eAID_KeyboardMouse,
                                EKeyId::eKI_Motion_OpenVR_Grip);
#endif

  // 鼠标旋转（VR模式下忽略）
  m_pInputComponent->RegisterAction("player", "mouse_rotateyaw",
                                    [this](int activationMode, float value) {
                                      if (!IsHMDActive()) {
                                        m_mouseDeltaRotation.x -= value;
                                      }
                                    });
  m_pInputComponent->BindAction("player", "mouse_rotateyaw", eAID_KeyboardMouse,
                                EKeyId::eKI_MouseX);

  m_pInputComponent->RegisterAction("player", "mouse_rotatepitch",
                                    [this](int activationMode, float value) {
                                      if (!IsHMDActive()) {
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

void CPlayerComponent::UpdateOpenVRControllerMapping() {
  IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
  if (!pHmdManager)
    return;

  IHmdDevice *pHmdDevice = pHmdManager->GetHmdDevice();
  if (!pHmdDevice || pHmdDevice->GetClass() != eHmdClass_OpenVR)
    return;

  const IHmdController *pController = pHmdDevice->GetController();
  if (!pController)
    return;

  EHmdController controllersToCheck[] = {eHmdController_OpenVR_1,
                                         eHmdController_OpenVR_2};

  bool leftAssigned = false;
  bool rightAssigned = false;
  EHmdController newLeft = m_leftHandController;
  EHmdController newRight = m_rightHandController;

  // 第一步：获取 SteamVR 明确的角色分配
  for (EHmdController id : controllersToCheck) {
    if (pController->IsConnected(id)) {
      EHmdControllerRole role = pController->GetControllerRole(id);

      if (role == eHmdControllerRole_LeftHand) {
        newLeft = id;
        leftAssigned = true;
      } else if (role == eHmdControllerRole_RightHand) {
        newRight = id;
        rightAssigned = true;
      }
    }
  }

  // 第二步：推理兜底策略 (Process of Elimination)
  if (rightAssigned && !leftAssigned) {
    EHmdController otherId = (newRight == eHmdController_OpenVR_1)
                                 ? eHmdController_OpenVR_2
                                 : eHmdController_OpenVR_1;
    if (pController->IsConnected(otherId)) {
      newLeft = otherId;
      leftAssigned = true;
    }
  } else if (leftAssigned && !rightAssigned) {
    EHmdController otherId = (newLeft == eHmdController_OpenVR_1)
                                 ? eHmdController_OpenVR_2
                                 : eHmdController_OpenVR_1;
    if (pController->IsConnected(otherId)) {
      newRight = otherId;
      rightAssigned = true;
    }
  }

  // 第三步：盲猜兜底 (Blind Guess)
  if (!leftAssigned && !rightAssigned) {
    bool b1 = pController->IsConnected(eHmdController_OpenVR_1);
    bool b2 = pController->IsConnected(eHmdController_OpenVR_2);
    if (b1 || b2) {
      if (!m_controllerMappingInitialized) {
        // 空间启发式判断 (Spatial Heuristic)
        // 取当前活跃手柄的位置，在头显本地坐标系中，如果 X > 0
        // 说明在头显右侧，反之在左侧
        EHmdController activeId =
            b1 ? eHmdController_OpenVR_1 : eHmdController_OpenVR_2;
        HmdTrackingState ts = pController->GetLocalTrackingState(activeId);

        if ((ts.statusFlags & eHmdStatus_PositionTracked) &&
            ts.pose.position.x > 0.0f) {
          // 在右侧，肯定是右手
          newRight = activeId;
          newLeft = (activeId == eHmdController_OpenVR_1)
                        ? eHmdController_OpenVR_2
                        : eHmdController_OpenVR_1;
        } else {
          // 在左侧，或者是默认情况
          newLeft = activeId;
          newRight = (activeId == eHmdController_OpenVR_1)
                         ? eHmdController_OpenVR_2
                         : eHmdController_OpenVR_1;
        }
      }
      leftAssigned = true;
      rightAssigned = true;
    }
  }

  // 第四步：冲突解决与映射提交
  if (leftAssigned || rightAssigned) {
    // 确保绝对不冲突
    if (newLeft == newRight) {
      newLeft = (newRight == eHmdController_OpenVR_1) ? eHmdController_OpenVR_2
                                                      : eHmdController_OpenVR_1;
    }
    m_leftHandController = newLeft;
    m_rightHandController = newRight;
    m_controllerMappingInitialized = true;
  } else {
    // 彻底没有手柄连接
    m_controllerMappingInitialized = false;
  }
}

bool CPlayerComponent::IsHMDActive() const {
  // 检查是否有活动的HMD设备
  IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
  if (!pHmdManager)
    return false;

  IHmdDevice *pHmdDevice = pHmdManager->GetHmdDevice();
  return pHmdDevice != nullptr;
}

Vec2 CPlayerComponent::GetLeftControllerStickInput() const {
  // 获取HMD管理器
  IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
  if (!pHmdManager)
    return ZERO;

  // 获取HMD设备
  IHmdDevice *pHmdDevice = pHmdManager->GetHmdDevice();
  if (!pHmdDevice)
    return ZERO;

  // 获取控制器接口
  const IHmdController *pController = pHmdDevice->GetController();
  if (!pController)
    return ZERO;

  Vec2 stickInput = ZERO;

  if (pHmdDevice->GetClass() == eHmdClass_Oculus) {
    // Oculus Touch 左手柄
    if (pController->IsConnected(eHmdController_OculusLeftHand)) {
      stickInput = pController->GetThumbStickValue(
          eHmdController_OculusLeftHand, eKI_Motion_OculusTouch_StickL_X);
    }
  } else if (pHmdDevice->GetClass() == eHmdClass_OpenVR) {
    // OpenVR 左手柄 - 信任映射层
    if (m_controllerMappingInitialized &&
        pController->IsConnected(m_leftHandController)) {
      stickInput = pController->GetThumbStickValue(
          m_leftHandController, eKI_Motion_OpenVR_TouchPad_X);
    }
  }

  return stickInput;
}

Vec2 CPlayerComponent::GetRightControllerStickInput() const {
  // 获取HMD管理器
  IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
  if (!pHmdManager)
    return ZERO;

  // 获取HMD设备
  IHmdDevice *pHmdDevice = pHmdManager->GetHmdDevice();
  if (!pHmdDevice)
    return ZERO;

  // 获取控制器接口
  const IHmdController *pController = pHmdDevice->GetController();
  if (!pController)
    return ZERO;

  Vec2 stickInput = ZERO;

  if (pHmdDevice->GetClass() == eHmdClass_Oculus) {
    // Oculus Touch 右手柄
    if (pController->IsConnected(eHmdController_OculusRightHand)) {
      stickInput = pController->GetThumbStickValue(
          eHmdController_OculusRightHand, eKI_Motion_OculusTouch_StickR_X);
    }
  } else if (pHmdDevice->GetClass() == eHmdClass_OpenVR) {
    // OpenVR 右手柄 - 信任映射层
    if (m_controllerMappingInitialized &&
        pController->IsConnected(m_rightHandController)) {
      stickInput = pController->GetThumbStickValue(
          m_rightHandController, eKI_Motion_OpenVR_TouchPad_X);
    }
  }

  return stickInput;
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
    UpdateOpenVRControllerMapping();

    const float frameTime = event.fParam[0];


    const float moveSpeed = 6.5f;
    const float deadZone = 0.2f;
    const bool applyMovement = true;

    // Read controller input (prefer HMD controller)
    Vec2 controllerInput = ZERO;
    Vec2 rightStickInput = ZERO;
    const bool hmdActive = IsHMDActive();
    if (hmdActive) {
      // 标准VR控制方案：左手移动，右手转向
      controllerInput = GetLeftControllerStickInput();  // 左手控制移动
      rightStickInput = GetRightControllerStickInput(); // 右手控制转向

      // 跳跃使用右控制器 A 键（仅此触发）
      IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
      IHmdDevice *pHmdDevice =
          pHmdManager ? pHmdManager->GetHmdDevice() : nullptr;
      const IHmdController *pController =
          pHmdDevice ? pHmdDevice->GetController() : nullptr;
      static bool wasJumpPressed = false;
      bool isJumpPressed = false;
      if (pController && m_controllerMappingInitialized) {
        if (pController->IsConnected(m_rightHandController)) {
          // 仅检测 A 按键
          isJumpPressed = pController->IsButtonPressed(m_rightHandController,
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
    // 每帧渲染 UI
    if (m_pHealthbarUI) {
      if (!m_bLogUIActive && m_pHealthbarUI->IsVisible()) {
        m_pHealthbarUI->SetVisible(false);
      } else if (m_bLogUIActive && m_pHealthbarUI->IsVisible()) {
        auto pPlayer = m_pHealthbarUI->GetFlashPlayer();
        if (pPlayer) {
          pPlayer->Advance(frameTime);
          pPlayer->Render();
        }
      }
    }
    if (m_pOutputUI) {
      if (!m_bLogUIActive && m_pOutputUI->IsVisible()) {
        m_pOutputUI->SetVisible(false);
      } else if (m_bLogUIActive && m_pOutputUI->IsVisible()) {
        auto pPlayer = m_pOutputUI->GetFlashPlayer();
        if (pPlayer) {
          pPlayer->Advance(frameTime);
          pPlayer->Render();
        }
      }
    }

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
        bool bLeftValid = m_controllerMappingInitialized &&
                          pController->IsConnected(m_leftHandController);
        bool bRightValid = m_controllerMappingInitialized &&
                           pController->IsConnected(m_rightHandController);

        HmdTrackingState leftTS =
            bLeftValid
                ? pController->GetLocalTrackingState(m_leftHandController)
                : HmdTrackingState();
        if (!bLeftValid || !(leftTS.statusFlags & eHmdStatus_PositionTracked)) {
          leftTS.statusFlags = 0;                           // 强制标记为未追踪
          leftTS.pose.position = Vec3(0.0f, 0.0f, -100.0f); // 移到地下隐藏
        }

        HmdTrackingState rightTS =
            bRightValid
                ? pController->GetLocalTrackingState(m_rightHandController)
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

        // === VR Controller Interaction（行业标准：Kinematic Follow + 历史速度投掷）===
        auto handleControllerInteraction = [&](IEntity *pCtrl,
                                               EHmdController ctrlId,
                                               const HmdTrackingState& ts,
                                               SVRHandGrabState &grabState,
                                               bool isLeftHand,
                                               bool& handHitEntity33) {
          handHitEntity33 = false;
          if (!pCtrl || !pController)
            return;
          if (!(ts.statusFlags & eHmdStatus_PositionTracked) || !(ts.statusFlags & eHmdStatus_OrientationTracked))
            return;

          Vec3 ctrlWorldPos = pCtrl->GetWorldPos();
          Quat ctrlWorldRot = pCtrl->GetWorldRotation();
          Vec3 ctrlForward  = ctrlWorldRot * Vec3(0.0f, 1.0f, 0.0f);

          // --- Grip 和 Trigger 按键状态 ---
          const bool gripPressed     = pController->IsButtonPressed(ctrlId, eKI_Motion_OpenVR_Grip);
          const bool triggerPressed  = pController->IsButtonPressed(ctrlId, eKI_Motion_OpenVR_Trigger);

          const bool gripJustPressed    = gripPressed && !grabState.wasGripPressed;
          const bool triggerJustPressed = triggerPressed && !grabState.wasTriggerPressed;
          
          bool doRelease = false;
          if (grabState.currentGrabMode == SVRHandGrabState::EGrabMode::Relative) {
              doRelease = !gripPressed && grabState.wasGripPressed;
          } else if (grabState.currentGrabMode == SVRHandGrabState::EGrabMode::SnapToCenter) {
              // SnapToCenter is retained for compatibility but Trigger release is disabled.
          }

          grabState.wasGripPressed    = gripPressed;
          grabState.wasTriggerPressed = triggerPressed;

          // --- 射线检测 ---
          ray_hit hit;
          memset(&hit, 0, sizeof(hit));
          IPhysicalEntity* pSkipEnts[3];
          int nSkip = 0;
          if (m_pEntity->GetPhysicalEntity())
            pSkipEnts[nSkip++] = m_pEntity->GetPhysicalEntity();
          if (pCtrl->GetPhysicalEntity())
            pSkipEnts[nSkip++] = pCtrl->GetPhysicalEntity();
          IEntity* pCurGrabbed = gEnv->pEntitySystem->GetEntity(grabState.grabbedEntityId);
          if (pCurGrabbed && pCurGrabbed->GetPhysicalEntity())
            pSkipEnts[nSkip++] = pCurGrabbed->GetPhysicalEntity();

          const float maxRayDist = 10.0f;
          int objTypes   = ent_rigid | ent_sleeping_rigid | ent_static | ent_living | ent_terrain;
          unsigned rwi_f = rwi_colltype_any | rwi_stop_at_pierceable;
          int numHits = gEnv->pPhysicalWorld->RayWorldIntersection(
              ctrlWorldPos, ctrlForward * maxRayDist, objTypes, rwi_f, &hit, 1, pSkipEnts, nSkip);
          bool hasHit  = (numHits > 0 && hit.dist > 0.0f);
          Vec3 hitPoint = hasHit ? hit.pt : (ctrlWorldPos + ctrlForward * maxRayDist);

          // Debug the target independently for each controller ray.
          IEntity* pRayHitEntity = hasHit && hit.pCollider
              ? gEnv->pEntitySystem->GetEntityFromPhysics(hit.pCollider)
              : nullptr;
          IMaterial* pHitMaterial = pRayHitEntity ? pRayHitEntity->GetMaterial() : nullptr;
          const bool hitEntity33 = pRayHitEntity &&
              (strcmp(pRayHitEntity->GetName(), "Entity-33") == 0 ||
               (pHitMaterial && strstr(pHitMaterial->GetName(), "objects/test/crosshair")));
          if (hitEntity33) {
            float u = 0.0f;
            float v = 0.0f;
            const int returnedEntityId = gEnv->pRenderer->GetDetailedRayHitInfo(
                hit.pCollider, ctrlWorldPos, ctrlForward, maxRayDist, &u, &v);

            if (returnedEntityId >= 0) {
              if (!m_pCachedFlashPlayer)
                m_pCachedFlashPlayer = FindFlashPlayerFromEntity(pRayHitEntity);
              if (m_pCachedFlashPlayer) {
                if (!m_fsCommandHandlerRegistered) {
                  m_pCachedFlashPlayer->SetFSCommandHandler(this);
                  m_fsCommandHandlerRegistered = true;
                }
                const float flashV = v;
                SFlashVarValue args[3] = {
                  SFlashVarValue(u),
                  SFlashVarValue(flashV),
                  SFlashVarValue(triggerJustPressed)
                };
                m_pCachedFlashPlayer->Invoke("_root.SetRayCursorPos", args, 3);
                m_bRayCursorVisible = true;
                handHitEntity33 = true;
              }
            }
          }

          // Draw the ray through AuxGeom so visibility does not depend on loading a debug mesh.
          gEnv->pRenderer->GetIRenderAuxGeom()->DrawLine(
              ctrlWorldPos, isLeftHand ? ColorB(0, 180, 255, 255) : ColorB(255, 80, 80, 255),
              hitPoint, isLeftHand ? ColorB(0, 180, 255, 255) : ColorB(255, 80, 80, 255),
              3.0f);

          // --- 绘制指针射线（终极方案：用真实实体缩放，100% 在 VR 中可见）---
          IEntity* pRayEntity = gEnv->pEntitySystem->GetEntity(grabState.pointerRayEntityId);
          if (!pRayEntity) {
            SEntitySpawnParams spawnParams;
            spawnParams.pClass = gEnv->pEntitySystem->GetClassRegistry()->FindClass("BasicEntity");
            spawnParams.sName = isLeftHand ? "VR_Ray_Left" : "VR_Ray_Right";
            pRayEntity = gEnv->pEntitySystem->SpawnEntity(spawnParams);
            if (pRayEntity) {
              pRayEntity->LoadGeometry(0, "Editor/Objects/box.cgf");
              grabState.pointerRayEntityId = pRayEntity->GetId();
              // 挂载到控制器上
              pCtrl->AttachChild(pRayEntity, SChildAttachParams(IEntity::ATTACHMENT_KEEP_TRANSFORMATION));
            }
          }

          if (pRayEntity) {
            if (grabState.grabbedEntityId == INVALID_ENTITYID) {
              pRayEntity->Hide(false);
              float rayLength = hasHit ? hit.dist : maxRayDist;
              // CryEngine box.cgf 的中心在原点，我们需要拉伸 Y 轴（长度），并把中心点前移一半长度，使射线起点在控制器
              Matrix34 localTM = Matrix34::CreateIdentity();
              // 恢复加粗射线：将 X 和 Z 轴的缩放改为 0.015f（1.5厘米）
              localTM.SetScale(Vec3(0.015f, rayLength, 0.015f));
              localTM.SetTranslation(Vec3(0.0f, rayLength * 0.5f, 0.0f));
              pRayEntity->SetLocalTM(localTM);

              // 碰撞点还可以额外用 AuxGeom 画个球，就算不可见也不影响主体射线
              if (hasHit) {
                gEnv->pRenderer->GetIRenderAuxGeom()->DrawSphere(hitPoint, 0.04f, ColorB(255, 255, 0, 200));
              }
            } else {
              pRayEntity->Hide(true);
            }
          }

          // =========================================================
          // 状态机：未持物 / 持物中
          // =========================================================
          if (grabState.grabbedEntityId == INVALID_ENTITYID) {
            // ---------- 未持物：检测抓取 ----------
            if (gripJustPressed && hasHit && hit.pCollider) {
              IEntity* pTarget = gEnv->pEntitySystem->GetEntityFromPhysics(hit.pCollider);
              if (pTarget && pTarget != m_pEntity) {
                Vec3 objPos = pTarget->GetWorldPos();
                Quat objRot = pTarget->GetWorldRotation();
                Quat invCtrl = ctrlWorldRot.GetInverted();

                // Grip -> 保持相对位置 (Relative)
                grabState.currentGrabMode    = SVRHandGrabState::EGrabMode::Relative;
                grabState.grabLocalOffset    = invCtrl * (objPos - ctrlWorldPos);
                grabState.grabLocalRotOffset = invCtrl * objRot;

                grabState.grabbedEntityId = pTarget->GetId();
                grabState.ResetHistory();
                grabState.AddHistory(ctrlWorldPos, gEnv->pTimer->GetCurrTime());

                // 把物理体切换为 "sleeping"（1）= 不再自由模拟，但保留碰撞体积
                IPhysicalEntity* pPhys = pTarget->GetPhysicalEntity();
                if (pPhys) {
                  pe_params_pos p;
                  p.iSimClass = 1; // sleeping rigid
                  pPhys->SetParams(&p);
                }

                CryLogAlways("[Grab] %s grabbed '%s'", isLeftHand ? "Left" : "Right", pTarget->GetName());
              }
            }
          } else {
            // ---------- 持物中：每帧跟随控制器 ----------
            IEntity* pGrabbed = gEnv->pEntitySystem->GetEntity(grabState.grabbedEntityId);
            if (!pGrabbed) {
              grabState.grabbedEntityId = INVALID_ENTITYID;
              return;
            }

            // 计算期望位置（世界空间）
            Vec3 desiredPos = ctrlWorldPos + ctrlWorldRot * grabState.grabLocalOffset;
            Quat desiredRot = ctrlWorldRot * grabState.grabLocalRotOffset;

            // 用 pe_params_pos 直接移动物理体到期望位置（不走物理模拟）
            IPhysicalEntity* pPhys = pGrabbed->GetPhysicalEntity();
            if (pPhys) {
              pe_params_pos p;
              p.pos       = desiredPos;
              p.q         = desiredRot;
              p.iSimClass = 1; // 保持 sleeping
              pPhys->SetParams(&p);
            }
            // 同步渲染实体位置
            pGrabbed->SetWorldTM(Matrix34::Create(Vec3(1.f), desiredRot, desiredPos));

            // 记录控制器位置历史，用于投掷速度
            grabState.AddHistory(ctrlWorldPos, gEnv->pTimer->GetCurrTime());

            // ---------- 松手：投掷 ----------
            if (doRelease) {
              // 从位置历史计算速度（比单帧 OpenVR 数据更稳定）
              Vec3 throwVel = grabState.ComputeThrowVelocity() * 3.0f;

              if (pPhys) {
                // 唤醒物理体（切换为 active rigid = 2）
                pe_params_pos wakeUp;
                wakeUp.iSimClass = 2;
                pPhys->SetParams(&wakeUp);

                // 施加线速度 + 角速度
                pe_action_set_velocity setVel;
                setVel.v = throwVel;
                setVel.w = m_pEntity->GetRotation() * ts.pose.angularVelocity;
                pPhys->Action(&setVel);

                CryLogAlways("[Throw] %s threw '%s' vel=(%.2f,%.2f,%.2f)",
                             isLeftHand ? "Left" : "Right", pGrabbed->GetName(),
                             throwVel.x, throwVel.y, throwVel.z);
              }
              grabState.grabbedEntityId = INVALID_ENTITYID;
            }
          }
        };

        bool leftHit = false;
        bool rightHit = false;
        handleControllerInteraction(pLeftCtrl, m_leftHandController, leftTS, m_grabLeft,
                                    true, leftHit);
        handleControllerInteraction(pRightCtrl, m_rightHandController, rightTS, m_grabRight,
                                    false, rightHit);

        if (!leftHit && !rightHit && m_bRayCursorVisible && m_pCachedFlashPlayer) {
          SFlashVarValue hideArgs[2] = { SFlashVarValue(-1.0f), SFlashVarValue(-1.0f) };
          m_pCachedFlashPlayer->Invoke("_root.SetRayCursorPos", hideArgs, 2);
          m_bRayCursorVisible = false;
        }

        // === 关节动画控制 (Trigger, Grip, Joystick) ===
        // 使用 IAnimationOperatorQueue 来设置关节旋转
        // Grip 平滑过渡的静态变量（因为硬件只返回 bool，CryEngine OpenVR 不支持
        // Grip 模拟值）
        static float s_smoothGripL = 0.0f;
        static float s_smoothGripR = 0.0f;

        auto setupControllerAnimation = [&](IEntity *pEnt,
                                            EHmdController ctrlId,
                                            float &smoothGrip,
                                            bool isLeftHand) {
          if (!pEnt || !pController)
            return;

          ICharacterInstance *pChar = nullptr;
          for (int slot = 0; slot < 8; ++slot) {
            pChar = pEnt->GetCharacter(slot);
            if (pChar)
              break;
          }

          if (!pChar)
            return;

          ISkeletonAnim *pSkelAnim = pChar->GetISkeletonAnim();
          if (!pSkelAnim)
            return;

          IDefaultSkeleton &rIDefaultSkeleton = pChar->GetIDefaultSkeleton();

          // 获取关节ID
          const int16 jTrig = rIDefaultSkeleton.GetJointIDByName("trigger");
          const int16 jGrip = rIDefaultSkeleton.GetJointIDByName("grip");
          const int16 jStick = rIDefaultSkeleton.GetJointIDByName("thumbstick");
          const int16 jMenu =
              rIDefaultSkeleton.GetJointIDByName("menu"); // 左手 Menu 按键

          // A/B/X/Y 按键关节 - 根据实际骨骼名称
          // 左控制器: x, y
          // 右控制器: a, b
          int16 jBtnA = -1; // A 或 X 按键
          int16 jBtnB = -1; // B 或 Y 按键

          if (isLeftHand) {
            jBtnA = rIDefaultSkeleton.GetJointIDByName("x"); // 左手 X 按键
            jBtnB = rIDefaultSkeleton.GetJointIDByName("y"); // 左手 Y 按键
          } else {
            jBtnA = rIDefaultSkeleton.GetJointIDByName("a"); // 右手 A 按键
            jBtnB = rIDefaultSkeleton.GetJointIDByName("b"); // 右手 B 按键
          }

          // 读取控制器输入
          const float trigVal =
              pController->GetTriggerValue(ctrlId, eKI_Motion_OpenVR_Trigger);

          // 使用新的 GetGripValue API 获取 Grip 模拟值
          float gripAnalog = pController->GetGripValue(ctrlId);
          if (gripAnalog <= 0.0f) {
            const bool gripPressed =
                pController->IsButtonPressed(ctrlId, eKI_Motion_OpenVR_Grip);
            const float gripTarget = gripPressed ? 1.0f : 0.0f;
            const float gripSmoothSpeed = 25.0f;
            smoothGrip += (gripTarget - smoothGrip) *
                          min(1.0f, frameTime * gripSmoothSpeed);
          } else {
            smoothGrip = gripAnalog;
          }

          // TouchPad/Thumbstick X 和 Y 值
          const Vec2 stickVal = pController->GetThumbStickValue(
              ctrlId, eKI_Motion_OpenVR_TouchPad_X);
          const float stickX = stickVal.x;
          const float stickY = stickVal.y;

          // A/X 按键状态（eKI_Motion_OpenVR_A）
          const bool btnAPressed =
              pController->IsButtonPressed(ctrlId, eKI_Motion_OpenVR_A);
          const bool btnATouched =
              pController->IsButtonTouched(ctrlId, eKI_Motion_OpenVR_A);

          // B/Y 按键状态（eKI_Motion_OpenVR_ApplicationMenu）
          const bool btnBPressed = pController->IsButtonPressed(
              ctrlId, eKI_Motion_OpenVR_ApplicationMenu);
          const bool btnBTouched = pController->IsButtonTouched(
              ctrlId, eKI_Motion_OpenVR_ApplicationMenu);

          // ========== 可调参数 ==========
          // Trigger
          const float trigAngle = 20.0f; // Trigger 最大旋转角度（度）

          // Grip
          const float gripDistance = 0.0005f; // Grip 最大平移距离（米）

          // Thumbstick
          const float stickAngleX = 20.0f; // Thumbstick X轴最大倾斜角度
          const float stickAngleY = 20.0f; // Thumbstick Y轴最大倾斜角度

          // A/X 按键偏移（米）
          const float btnA_Press_X = 0.0f; // A/X 按下时 X 偏移
          const float btnA_Press_Y = 0.0f; // A/X 按下时 Y 偏移
          const float btnA_Press_Z = 0.0f; // A/X 按下时 Z 偏移（负值=向下）
          const float btnA_Touch_X = 0.0f; // A/X 触摸时 X 偏移
          const float btnA_Touch_Y = 0.0f; // A/X 触摸时 Y 偏移
          const float btnA_Touch_Z = 0.0f; // A/X 触摸时 Z 偏移

          // B/Y 按键偏移（米）
          const float btnB_Press_X = 0.0f; // B/Y 按下时 X 偏移
          const float btnB_Press_Y = 0.0f; // B/Y 按下时 Y 偏移
          const float btnB_Press_Z = 0.0f; // B/Y 按下时 Z 偏移（负值=向下）
          const float btnB_Touch_X = 0.0f; // B/Y 触摸时 X 偏移
          const float btnB_Touch_Y = 0.0f; // B/Y 触摸时 Y 偏移
          const float btnB_Touch_Z = 0.0f; // B/Y 触摸时 Z 偏移
          // ================================

          // 计算变换
          // Trigger: 绕 X 轴旋转
          const Quat rotTrig =
              Quat::CreateRotationX(DEG2RAD(trigAngle * trigVal));

          // Grip: 左右控制器分开控制方向
          const float gripDir = isLeftHand ? 1.0f : -1.0f;
          const Vec3 posGrip =
              Vec3(gripDir * gripDistance * smoothGrip, 0.0f, 0.0f);

          // Thumbstick: 组合旋转
          const Quat rotStickX =
              Quat::CreateRotationY(DEG2RAD(stickX * stickAngleX));
          const Quat rotStickY =
              Quat::CreateRotationX(DEG2RAD(stickY * stickAngleY));
          const Quat rotStick = rotStickY * rotStickX;

          // A/X 按键偏移
          Vec3 posBtnA = ZERO;
          if (btnAPressed)
            posBtnA = Vec3(btnA_Press_X, btnA_Press_Y, btnA_Press_Z);
          else if (btnATouched)
            posBtnA = Vec3(btnA_Touch_X, btnA_Touch_Y, btnA_Touch_Z);

          // B/Y 按键偏移
          Vec3 posBtnB = ZERO;
          if (btnBPressed)
            posBtnB = Vec3(btnB_Press_X, btnB_Press_Y, btnB_Press_Z);
          else if (btnBTouched)
            posBtnB = Vec3(btnB_Touch_X, btnB_Touch_Y, btnB_Touch_Z);

          // 创建 OperatorQueue 并推送关节变换
          IAnimationOperatorQueuePtr pOperatorQueue;
          if (CryCreateClassInstanceForInterface(
                  cryiidof<IAnimationOperatorQueue>(), pOperatorQueue)) {
            if (jTrig >= 0) {
              pOperatorQueue->PushOrientation(
                  jTrig, IAnimationOperatorQueue::eOp_AdditiveRelative,
                  rotTrig);
            }
            if (jGrip >= 0) {
              pOperatorQueue->PushPosition(
                  jGrip, IAnimationOperatorQueue::eOp_AdditiveRelative,
                  posGrip);
            }
            if (jStick >= 0) {
              pOperatorQueue->PushOrientation(
                  jStick, IAnimationOperatorQueue::eOp_AdditiveRelative,
                  rotStick);
            }
            if (jBtnA >= 0 && !posBtnA.IsZero()) {
              pOperatorQueue->PushPosition(
                  jBtnA, IAnimationOperatorQueue::eOp_AdditiveRelative,
                  posBtnA);
            }
            if (jBtnB >= 0 && !posBtnB.IsZero()) {
              pOperatorQueue->PushPosition(
                  jBtnB, IAnimationOperatorQueue::eOp_AdditiveRelative,
                  posBtnB);
            }

            // 推送姿态修改器到动画层
            pSkelAnim->PushPoseModifier(15, pOperatorQueue,
                                        "VRControllerAnimation");
          }
        };
        // 动态使用已映射且验证的控制器读取输入来驱动手指动画
        if (bLeftValid) {
          setupControllerAnimation(pLeftCtrl, m_leftHandController,
                                   s_smoothGripL, true); // 左手实体用动态映射
        }
        if (bRightValid) {
          setupControllerAnimation(pRightCtrl, m_rightHandController,
                                   s_smoothGripR, false); // 右手实体用动态映射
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
#if 0
    // === OpenVR 详细输入轮询与编码输出 ===
    // A/X 按键需要重新编译引擎后才能使用 eKI_Motion_OpenVR_A
    {
      IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
      IHmdDevice *pHmdDevice =
          pHmdManager ? pHmdManager->GetHmdDevice() : nullptr;
      const IHmdController *pCtrl =
          pHmdDevice ? pHmdDevice->GetController() : nullptr;
      if (pCtrl) {
        struct BtnState {
          bool press = false;
          bool touch = false;
        };
        auto dumpCtrl = [&](EHmdController cid, const char *tag) {
          // 所有 CryEngine OpenVR 支持的按钮
          BtnState tp, grip, sys, appmenu, trigBtn, btnA;
          tp.press = pCtrl->IsButtonPressed(cid, eKI_Motion_OpenVR_TouchPadBtn);
          tp.touch = pCtrl->IsButtonTouched(cid, eKI_Motion_OpenVR_TouchPadBtn);
          grip.press = pCtrl->IsButtonPressed(cid, eKI_Motion_OpenVR_Grip);
          grip.touch = pCtrl->IsButtonTouched(cid, eKI_Motion_OpenVR_Grip);
          sys.press = pCtrl->IsButtonPressed(cid, eKI_Motion_OpenVR_System);
          sys.touch = pCtrl->IsButtonTouched(cid, eKI_Motion_OpenVR_System);
          appmenu.press =
              pCtrl->IsButtonPressed(cid, eKI_Motion_OpenVR_ApplicationMenu);
          appmenu.touch =
              pCtrl->IsButtonTouched(cid, eKI_Motion_OpenVR_ApplicationMenu);
          trigBtn.press =
              pCtrl->IsButtonPressed(cid, eKI_Motion_OpenVR_TriggerBtn);
          trigBtn.touch =
              pCtrl->IsButtonTouched(cid, eKI_Motion_OpenVR_TriggerBtn);
          // A/X 按键 - 按下和触摸状态
          btnA.press = pCtrl->IsButtonPressed(cid, eKI_Motion_OpenVR_A);
          btnA.touch = pCtrl->IsButtonTouched(cid, eKI_Motion_OpenVR_A);

          float trig = pCtrl->GetTriggerValue(cid, eKI_Motion_OpenVR_Trigger);
          float gripVal = pCtrl->GetGripValue(cid); // 新增：Grip 模拟值
          Vec2 pad =
              pCtrl->GetThumbStickValue(cid, eKI_Motion_OpenVR_TouchPad_X);

          // 静态变量用于检测变化（左右各一组）
          static bool prev_tp_press_L = false, prev_tp_touch_L = false,
                      prev_grip_press_L = false, prev_grip_touch_L = false;
          static bool prev_tp_press_R = false, prev_tp_touch_R = false,
                      prev_grip_press_R = false, prev_grip_touch_R = false;
          static bool prev_sys_press_L = false, prev_sys_touch_L = false,
                      prev_appmenu_press_L = false,
                      prev_appmenu_touch_L = false;
          static bool prev_sys_press_R = false, prev_sys_touch_R = false,
                      prev_appmenu_press_R = false,
                      prev_appmenu_touch_R = false;
          static bool prev_trigBtn_press_L = false,
                      prev_trigBtn_press_R = false;
          static bool prev_btnA_press_L = false, prev_btnA_press_R = false;
          static bool prev_btnA_touch_L = false,
                      prev_btnA_touch_R = false; // A/X 触摸状态
          static float prev_trig_L = 0.f, prev_trig_R = 0.f;
          static float prev_grip_L = 0.f, prev_grip_R = 0.f; // Grip 模拟值
          static float prev_pad_x_L = 0.f, prev_pad_y_L = 0.f;
          static float prev_pad_x_R = 0.f, prev_pad_y_R = 0.f;

          // 根据动态映射判断是否为左手
          bool isLeft =
              m_controllerMappingInitialized && (cid == m_leftHandController);
          bool &prev_tp_press = isLeft ? prev_tp_press_L : prev_tp_press_R;
          bool &prev_tp_touch = isLeft ? prev_tp_touch_L : prev_tp_touch_R;
          bool &prev_grip_press =
              isLeft ? prev_grip_press_L : prev_grip_press_R;
          bool &prev_grip_touch =
              isLeft ? prev_grip_touch_L : prev_grip_touch_R;
          bool &prev_sys_press = isLeft ? prev_sys_press_L : prev_sys_press_R;
          bool &prev_sys_touch = isLeft ? prev_sys_touch_L : prev_sys_touch_R;
          bool &prev_appmenu_press =
              isLeft ? prev_appmenu_press_L : prev_appmenu_press_R;
          bool &prev_appmenu_touch =
              isLeft ? prev_appmenu_touch_L : prev_appmenu_touch_R;
          bool &prev_trigBtn_press =
              isLeft ? prev_trigBtn_press_L : prev_trigBtn_press_R;
          bool &prev_btnA_press =
              isLeft ? prev_btnA_press_L : prev_btnA_press_R;
          bool &prev_btnA_touch =
              isLeft ? prev_btnA_touch_L : prev_btnA_touch_R; // 新增
          float &prev_trig = isLeft ? prev_trig_L : prev_trig_R;
          float &prev_grip = isLeft ? prev_grip_L : prev_grip_R; // 新增
          float &prev_pad_x = isLeft ? prev_pad_x_L : prev_pad_x_R;
          float &prev_pad_y = isLeft ? prev_pad_y_L : prev_pad_y_R;

          // TouchPad/Thumbstick 按钮状态变化
          if (tp.press && !prev_tp_press)
            CryLogAlways("VRTEST %s thumbstick_click PRESSED", tag);
          if (!tp.press && prev_tp_press)
            CryLogAlways("VRTEST %s thumbstick_click RELEASED", tag);
          if (tp.touch && !prev_tp_touch)
            CryLogAlways("VRTEST %s thumbstick TOUCHED", tag);
          if (!tp.touch && prev_tp_touch)
            CryLogAlways("VRTEST %s thumbstick UNTOUCHED", tag);

          // Grip 按钮状态变化
          if (grip.press && !prev_grip_press)
            CryLogAlways("VRTEST %s grip PRESSED", tag);
          if (!grip.press && prev_grip_press)
            CryLogAlways("VRTEST %s grip RELEASED", tag);
          if (grip.touch && !prev_grip_touch)
            CryLogAlways("VRTEST %s grip TOUCHED", tag);
          if (!grip.touch && prev_grip_touch)
            CryLogAlways("VRTEST %s grip UNTOUCHED", tag);

          // System 按钮状态变化
          if (sys.press && !prev_sys_press)
            CryLogAlways("VRTEST %s system PRESSED", tag);
          if (!sys.press && prev_sys_press)
            CryLogAlways("VRTEST %s system RELEASED", tag);
          if (sys.touch && !prev_sys_touch)
            CryLogAlways("VRTEST %s system TOUCHED", tag);
          if (!sys.touch && prev_sys_touch)
            CryLogAlways("VRTEST %s system UNTOUCHED", tag);

          // ApplicationMenu (B/Y) 按钮状态变化
          if (appmenu.press && !prev_appmenu_press)
            CryLogAlways("VRTEST %s B/Y PRESSED", tag);
          if (!appmenu.press && prev_appmenu_press)
            CryLogAlways("VRTEST %s B/Y RELEASED", tag);
          if (appmenu.touch && !prev_appmenu_touch)
            CryLogAlways("VRTEST %s B/Y TOUCHED", tag);
          if (!appmenu.touch && prev_appmenu_touch)
            CryLogAlways("VRTEST %s B/Y UNTOUCHED", tag);

          // TriggerBtn 按钮状态变化
          if (trigBtn.press && !prev_trigBtn_press)
            CryLogAlways("VRTEST %s trigger_click PRESSED", tag);
          if (!trigBtn.press && prev_trigBtn_press)
            CryLogAlways("VRTEST %s trigger_click RELEASED", tag);

          // A/X 按键状态变化（按下和触摸）
          if (btnA.press && !prev_btnA_press)
            CryLogAlways("VRTEST %s A/X PRESSED", tag);
          if (!btnA.press && prev_btnA_press)
            CryLogAlways("VRTEST %s A/X RELEASED", tag);
          if (btnA.touch && !prev_btnA_touch)
            CryLogAlways("VRTEST %s A/X TOUCHED", tag);
          if (!btnA.touch && prev_btnA_touch)
            CryLogAlways("VRTEST %s A/X UNTOUCHED", tag);

          // Trigger 模拟值变化
          if (fabsf(trig - prev_trig) > 0.02f)
            CryLogAlways("VRTEST %s trigger=%.3f", tag, trig);

          // Grip 模拟值变化（新增）
          if (fabsf(gripVal - prev_grip) > 0.02f)
            CryLogAlways("VRTEST %s grip_analog=%.3f", tag, gripVal);

          // Thumbstick X/Y 值变化
          if (fabsf(pad.x - prev_pad_x) > 0.02f)
            CryLogAlways("VRTEST %s stick_x=%.3f", tag, pad.x);
          if (fabsf(pad.y - prev_pad_y) > 0.02f)
            CryLogAlways("VRTEST %s stick_y=%.3f", tag, pad.y);

          // 保存当前状态
          prev_tp_press = tp.press;
          prev_tp_touch = tp.touch;
          prev_grip_press = grip.press;
          prev_grip_touch = grip.touch;
          prev_sys_press = sys.press;
          prev_sys_touch = sys.touch;
          prev_appmenu_press = appmenu.press;
          prev_appmenu_touch = appmenu.touch;
          prev_trigBtn_press = trigBtn.press;
          prev_btnA_press = btnA.press;
          prev_btnA_touch = btnA.touch; // 新增
          prev_trig = trig;
          prev_grip = gripVal; // 新增
          prev_pad_x = pad.x;
          prev_pad_y = pad.y;
        };
        // 使用动态映射输出日志
        if (m_controllerMappingInitialized) {
          if (pCtrl->IsConnected(m_leftHandController)) {
            dumpCtrl(m_leftHandController, "L");
          }
          if (pCtrl->IsConnected(m_rightHandController)) {
            dumpCtrl(m_rightHandController, "R");
          }
        }
      }
    }
#endif
  } break;

  case Cry::Entity::EEvent::Reset:
    m_isAlive = event.nParam[0] != 0;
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

void CPlayerComponent::UpdateDebugUI(const char *text) {
  if (m_pOutputUI && m_bLogUIActive) {
    SUIArguments args;
    args.AddArgument(text);
    m_pOutputUI->CallFunction("_global.UpdateLogText", args);
  }
}

void CPlayerComponent::LogToUI(const char *msg) {
  CryLogAlways("%s", msg);
  if (m_pOutputUI && m_bLogUIActive) {
    SUIArguments args;
    args.AddArgument(msg);
    m_pOutputUI->CallFunction("_global.UpdateLogText", args);
  }
}
void CPlayerComponent::OutputToUI(const char *text) {
  // 如果 UI 未激活，直接跳过，防止递归导致的崩溃
  if (!m_bLogUIActive || !m_pOutputUI)
    return;

  // 防止递归
  static bool s_isUpdating = false;
  if (s_isUpdating)
    return;

  // 限制输出频率（每帧最多一次，或每秒60次）
  static float s_lastOutputTime = 0.0f;
  float currentTime = gEnv->pTimer->GetCurrTime();
  if (currentTime - s_lastOutputTime < 0.016f) // 约60fps
  {
    // 频率太高，丢弃本次输出
    return;
  }
  s_lastOutputTime = currentTime;

  s_isUpdating = true;

  SUIArguments args;
  args.AddArgument(text);
  m_pOutputUI->CallFunction("_global.UpdateLogText", args);

  s_isUpdating = false;
}

void CPlayerLogCallback::OnWriteToConsole(const char *sText, bool bNewLine) {
  // 防止递归调用
  static bool s_isLogging = false;
  if (s_isLogging)
    return;
  s_isLogging = true;

  if (m_pPlayer) {
    string msg = sText;
    if (bNewLine)
      msg += "\n";
    m_pPlayer->OutputToUI(msg.c_str());
  }

  s_isLogging = false;
}
