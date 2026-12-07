// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#include "StdAfx.h"
#include "CVRPlayerAnimator.h"

#include <CryAnimation/IAnimationPoseModifier.h>
#include <CryAnimation/ICryAnimation.h>
#include <CryExtension/CryCreateClassInstance.h>

void CVRPlayerAnimator::UpdateHandAnimation(IEntity* pEnt, EHmdController ctrlId, float frameTime, bool isLeftHand, const IHmdController* pController)
{
  float& smoothGrip = isLeftHand ? s_smoothGripL : s_smoothGripR;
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

  const int16 jTrig = rIDefaultSkeleton.GetJointIDByName("trigger");
  const int16 jGrip = rIDefaultSkeleton.GetJointIDByName("grip");
  const int16 jStick = rIDefaultSkeleton.GetJointIDByName("thumbstick");
  const int16 jMenu = rIDefaultSkeleton.GetJointIDByName("menu");

  int16 jBtnA = -1;
  int16 jBtnB = -1;

  if (isLeftHand) {
    jBtnA = rIDefaultSkeleton.GetJointIDByName("x");
    jBtnB = rIDefaultSkeleton.GetJointIDByName("y");
  } else {
    jBtnA = rIDefaultSkeleton.GetJointIDByName("a");
    jBtnB = rIDefaultSkeleton.GetJointIDByName("b");
  }

  const float trigVal =
      pController->GetTriggerValue(ctrlId, eKI_Motion_OpenVR_Trigger);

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

  const Vec2 stickVal = pController->GetThumbStickValue(
      ctrlId, eKI_Motion_OpenVR_TouchPad_X);
  const float stickX = stickVal.x;
  const float stickY = stickVal.y;

  const bool btnAPressed =
      pController->IsButtonPressed(ctrlId, eKI_Motion_OpenVR_A);
  const bool btnATouched =
      pController->IsButtonTouched(ctrlId, eKI_Motion_OpenVR_A);

  const bool btnBPressed = pController->IsButtonPressed(
      ctrlId, eKI_Motion_OpenVR_ApplicationMenu);
  const bool btnBTouched = pController->IsButtonTouched(
      ctrlId, eKI_Motion_OpenVR_ApplicationMenu);

  const float trigAngle = 20.0f;
  const float gripDistance = 0.0005f;
  const float stickAngleX = 20.0f;
  const float stickAngleY = 20.0f;

  const float btnA_Press_X = 0.0f;
  const float btnA_Press_Y = -0.0001f;
  const float btnA_Press_Z = +0.0002f;
  const float btnA_Touch_X = 0.0f;
  const float btnA_Touch_Y = 0.0f;
  const float btnA_Touch_Z = 0.0f;

  const float btnB_Press_X = 0.0f;
  const float btnB_Press_Y = -0.0001f;
  const float btnB_Press_Z = +0.0002f;
  const float btnB_Touch_X = 0.0f;
  const float btnB_Touch_Y = 0.0f;
  const float btnB_Touch_Z = 0.0f;

  const Quat rotTrig =
      Quat::CreateRotationX(DEG2RAD(trigAngle * trigVal));

  const float gripDir = isLeftHand ? 1.0f : -1.0f;
  const Vec3 posGrip =
      Vec3(gripDir * gripDistance * smoothGrip, 0.0f, 0.0f);

  const Quat rotStickX =
      Quat::CreateRotationY(DEG2RAD(stickX * stickAngleX));
  const Quat rotStickY =
      Quat::CreateRotationX(DEG2RAD(stickY * stickAngleY));
  const Quat rotStick = rotStickY * rotStickX;

  Vec3 posBtnA = ZERO;
  if (btnAPressed)
    posBtnA = Vec3(btnA_Press_X, btnA_Press_Y, btnA_Press_Z);
  else if (btnATouched)
    posBtnA = Vec3(btnA_Touch_X, btnA_Touch_Y, btnA_Touch_Z);

  Vec3 posBtnB = ZERO;
  if (btnBPressed)
    posBtnB = Vec3(btnB_Press_X, btnB_Press_Y, btnB_Press_Z);
  else if (btnBTouched)
    posBtnB = Vec3(btnB_Touch_X, btnB_Touch_Y, btnB_Touch_Z);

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

    pSkelAnim->PushPoseModifier(15, pOperatorQueue,
                                "VRControllerAnimation");
  }
}
