// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#include "StdAfx.h"
#include "CVRPlayerInput.h"

#include <CrySystem/VR/IHMDManager.h>
#include <DefaultComponents/Input/InputComponent.h>

void CVRPlayerInput::Initialize(Cry::DefaultComponents::CInputComponent* pInput, const std::function<void(int, int)>& handleInputFlagChange,
	                            int moveLeft, int moveRight, int moveForward, int moveBack)
{
	if (!pInput)
		return;
	pInput->RegisterAction("player", "moveleft", [handleInputFlagChange, moveLeft](int activationMode, float value) {
		handleInputFlagChange(moveLeft, activationMode);
	});
	pInput->BindAction("player", "moveleft", eAID_KeyboardMouse, EKeyId::eKI_A);
	pInput->RegisterAction("player", "moveright", [handleInputFlagChange, moveRight](int activationMode, float value) {
		handleInputFlagChange(moveRight, activationMode);
	});
	pInput->BindAction("player", "moveright", eAID_KeyboardMouse, EKeyId::eKI_D);
	pInput->RegisterAction("player", "moveforward", [handleInputFlagChange, moveForward](int activationMode, float value) {
		handleInputFlagChange(moveForward, activationMode);
	});
	pInput->BindAction("player", "moveforward", eAID_KeyboardMouse, EKeyId::eKI_W);
	pInput->RegisterAction("player", "moveback", [handleInputFlagChange, moveBack](int activationMode, float value) {
		handleInputFlagChange(moveBack, activationMode);
	});
	pInput->BindAction("player", "moveback", eAID_KeyboardMouse, EKeyId::eKI_S);
}

void CVRPlayerInput::UpdateOpenVRControllerMapping()
{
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

  if (!leftAssigned && !rightAssigned) {
    bool b1 = pController->IsConnected(eHmdController_OpenVR_1);
    bool b2 = pController->IsConnected(eHmdController_OpenVR_2);
    if (b1 || b2) {
      if (!m_controllerMappingInitialized) {
        EHmdController activeId =
            b1 ? eHmdController_OpenVR_1 : eHmdController_OpenVR_2;
        HmdTrackingState ts = pController->GetLocalTrackingState(activeId);
        if ((ts.statusFlags & eHmdStatus_PositionTracked) &&
            ts.pose.position.x > 0.0f) {
          newRight = activeId;
          newLeft = (activeId == eHmdController_OpenVR_1)
                        ? eHmdController_OpenVR_2
                        : eHmdController_OpenVR_1;
        } else {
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

  if (leftAssigned || rightAssigned) {
    if (newLeft == newRight) {
      newLeft = (newRight == eHmdController_OpenVR_1) ? eHmdController_OpenVR_2
                                                      : eHmdController_OpenVR_1;
    }
    m_leftHandController = newLeft;
    m_rightHandController = newRight;
    m_controllerMappingInitialized = true;
  } else {
    m_controllerMappingInitialized = false;
  }
}

bool CVRPlayerInput::IsHMDActive() const
{
  IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
  if (!pHmdManager)
    return false;
  IHmdDevice *pHmdDevice = pHmdManager->GetHmdDevice();
  return pHmdDevice != nullptr;
}

Vec2 CVRPlayerInput::GetLeftControllerStickInput() const
{
  IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
  if (!pHmdManager)
    return ZERO;
  IHmdDevice *pHmdDevice = pHmdManager->GetHmdDevice();
  if (!pHmdDevice)
    return ZERO;
  const IHmdController *pController = pHmdDevice->GetController();
  if (!pController)
    return ZERO;

  Vec2 stickInput = ZERO;
  if (pHmdDevice->GetClass() == eHmdClass_Oculus) {
    if (pController->IsConnected(eHmdController_OculusLeftHand)) {
      stickInput = pController->GetThumbStickValue(
          eHmdController_OculusLeftHand, eKI_Motion_OculusTouch_StickL_X);
    }
  } else if (pHmdDevice->GetClass() == eHmdClass_OpenVR) {
    if (m_controllerMappingInitialized &&
        pController->IsConnected(m_leftHandController)) {
      stickInput = pController->GetThumbStickValue(
          m_leftHandController, eKI_Motion_OpenVR_TouchPad_X);
    }
  }
  return stickInput;
}

Vec2 CVRPlayerInput::GetRightControllerStickInput() const
{
  IHmdManager *pHmdManager = gEnv->pSystem->GetHmdManager();
  if (!pHmdManager)
    return ZERO;
  IHmdDevice *pHmdDevice = pHmdManager->GetHmdDevice();
  if (!pHmdDevice)
    return ZERO;
  const IHmdController *pController = pHmdDevice->GetController();
  if (!pController)
    return ZERO;

  Vec2 stickInput = ZERO;
  if (pHmdDevice->GetClass() == eHmdClass_Oculus) {
    if (pController->IsConnected(eHmdController_OculusRightHand)) {
      stickInput = pController->GetThumbStickValue(
          eHmdController_OculusRightHand, eKI_Motion_OculusTouch_StickR_X);
    }
  } else if (pHmdDevice->GetClass() == eHmdClass_OpenVR) {
    if (m_controllerMappingInitialized &&
        pController->IsConnected(m_rightHandController)) {
      stickInput = pController->GetThumbStickValue(
          m_rightHandController, eKI_Motion_OpenVR_TouchPad_X);
    }
  }
  return stickInput;
}
