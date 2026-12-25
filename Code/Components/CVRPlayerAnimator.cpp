// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#include "StdAfx.h"
#include "CVRPlayerAnimator.h"

#include <CryAnimation/IAnimationPoseModifier.h>
#include <CryAnimation/ICryAnimation.h>
#include <CryExtension/CryCreateClassInstance.h>
#include <CryRenderer/IRenderAuxGeom.h>
#include <IHmdOpenVRDevice.h>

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

bool CVRPlayerAnimator::UpdateHandSkeleton(IEntity* pHandEnt, bool isLeftHand, IHmdDevice* pHmdDevice)
{
  static double s_lastDiagTime[2] = { -1.0, -1.0 };
  const int handIdx = isLeftHand ? 0 : 1;
  const char* handLabel = isLeftHand ? "Left" : "Right";
  const double now = (gEnv && gEnv->pTimer) ? gEnv->pTimer->GetCurrTime() : 0.0;
  const bool doLog = (now - s_lastDiagTime[handIdx] >= 1.0);
  if (doLog)
    s_lastDiagTime[handIdx] = now;

  if (!pHandEnt || !pHmdDevice || pHmdDevice->GetClass() != eHmdClass_OpenVR)
  {
    if (doLog)
      CryLogAlways("[HandSkel] %s: early return (pHandEnt=%p, pHmdDevice=%p)", handLabel, pHandEnt, pHmdDevice);
    return false;
  }

  auto* pOpenVRDevice = static_cast<CryVR::OpenVR::IOpenVRDevice*>(pHmdDevice);
  CryVR::OpenVR::SOpenVRHandSkeleton skel;
  if (!pOpenVRDevice->GetHandSkeletonData(isLeftHand, skel) || !skel.active || skel.boneCount < 25)
  {
    if (doLog)
      CryLogAlways("[HandSkel] %s: GetHandSkeletonData failed (active=%d, boneCount=%u)", handLabel, (int)skel.active, skel.boneCount);
    return false;
  }

  ICharacterInstance* pChar = nullptr;
  for (int slot = 0; slot < 8; ++slot)
  {
    pChar = pHandEnt->GetCharacter(slot);
    if (pChar)
      break;
  }
  if (!pChar)
  {
    if (doLog)
      CryLogAlways("[HandSkel] %s: no ICharacterInstance on entity '%s'", handLabel, pHandEnt->GetName());
    return false;
  }

  ISkeletonAnim* pSkelAnim = pChar->GetISkeletonAnim();
  if (!pSkelAnim)
  {
    if (doLog)
      CryLogAlways("[HandSkel] %s: no ISkeletonAnim", handLabel);
    return false;
  }

  IDefaultSkeleton& rDefaultSkeleton = pChar->GetIDefaultSkeleton();

  struct BoneMapEntry
  {
    uint32 openVRBone;
    const char* jointName;
  };

  // Standard OpenVR 31-bone hand indices (VRSkeletalTransformSpace_Parent)
  // Step 1: test single index1 joint using BindPose delta + AdditiveRelative
  static const BoneMapEntry kLeftMap[] = {
       { 2,  "hands:b_l_thumb1" },  { 3,  "hands:b_l_thumb2" },  { 4,  "hands:b_l_thumb3" },
       { 6,  "hands:b_l_index1" },
       { 7,  "hands:b_l_index2" },  { 8,  "hands:b_l_index3" },
       { 11, "hands:b_l_middle1" }, { 12, "hands:b_l_middle2" }, { 13, "hands:b_l_middle3" },
       { 16, "hands:b_l_ring1" },   { 17, "hands:b_l_ring2" },   { 18, "hands:b_l_ring3" },
       { 21, "hands:b_l_pinky0" },  { 22, "hands:b_l_pinky1" },  { 23, "hands:b_l_pinky2" }, { 24, "hands:b_l_pinky3" },
  };
  static const BoneMapEntry kRightMap[] = {
       { 2,  "hands:b_r_thumb1" },  { 3,  "hands:b_r_thumb2" },  { 4,  "hands:b_r_thumb3" },
       { 6,  "hands:b_r_index1" },
       { 7,  "hands:b_r_index2" },  { 8,  "hands:b_r_index3" },
       { 11, "hands:b_r_middle1" }, { 12, "hands:b_r_middle2" }, { 13, "hands:b_r_middle3" },
       { 16, "hands:b_r_ring1" },   { 17, "hands:b_r_ring2" },   { 18, "hands:b_r_ring3" },
       { 21, "hands:b_r_pinky0" },  { 22, "hands:b_r_pinky1" },  { 23, "hands:b_r_pinky2" }, { 24, "hands:b_r_pinky3" },
  };

  if (!skel.hasRefPose)
  {
    if (doLog)
      CryLogAlways("[HandSkel] %s: waiting for BindPose reference transforms", handLabel);
    return false;
  }

  // Debug visualizer: FK along parent chain using OpenVR Parent-space positions & orientations
  {
    const uint32 boneCount = std::min<uint32>(skel.boneCount, CryVR::OpenVR::SOpenVRHandSkeleton::MaxBones);
    Vec3 pWorld[CryVR::OpenVR::SOpenVRHandSkeleton::MaxBones];
    Quat qWorld[CryVR::OpenVR::SOpenVRHandSkeleton::MaxBones];

    const Vec3 handWorldPos = pHandEnt->GetWorldPos();
    const Quat handWorldRot = pHandEnt->GetWorldRotation();

    for (uint32 i = 0; i < boneCount; ++i)
    {
      const int32 parent = skel.parentIndices[i];
      const Vec3 pLocal = skel.positions[i];
      const Quat qLocal = skel.orientations[i].GetNormalized();

      if (parent >= 0 && static_cast<uint32>(parent) < i)
      {
        qWorld[i] = (qWorld[parent] * qLocal).GetNormalized();
        pWorld[i] = pWorld[parent] + qWorld[parent] * pLocal;
      }
      else
      {
        qWorld[i] = (handWorldRot * qLocal).GetNormalized();
        pWorld[i] = handWorldPos + handWorldRot * pLocal;
      }
    }

    IRenderAuxGeom* pAux = (gEnv && gEnv->pRenderer) ? gEnv->pRenderer->GetIRenderAuxGeom() : nullptr;
    if (pAux)
    {
      const float axisLen = 0.02f;
      for (uint32 i = 0; i < boneCount; ++i)
      {
        const int32 parent = skel.parentIndices[i];
        if (parent >= 0 && static_cast<uint32>(parent) < boneCount)
        {
          pAux->DrawLine(pWorld[parent], ColorB(255, 255, 255, 255), pWorld[i], ColorB(255, 255, 255, 255), 1.5f);
        }

        // Local XYZ axes: R=X, G=Y, B=Z
        pAux->DrawLine(pWorld[i], ColorB(255, 0, 0, 255), pWorld[i] + qWorld[i] * Vec3(axisLen, 0.0f, 0.0f), ColorB(255, 0, 0, 255), 2.0f);
        pAux->DrawLine(pWorld[i], ColorB(0, 255, 0, 255), pWorld[i] + qWorld[i] * Vec3(0.0f, axisLen, 0.0f), ColorB(0, 255, 0, 255), 2.0f);
        pAux->DrawLine(pWorld[i], ColorB(0, 0, 255, 255), pWorld[i] + qWorld[i] * Vec3(0.0f, 0.0f, axisLen), ColorB(0, 0, 255, 255), 2.0f);
      }
    }

    // Small 0.01m cubes for all bones (0..boneCount-1)
    for (uint32 bIdx = 0; bIdx < boneCount; ++bIdx)
    {
      char dbgName[64];
      cry_sprintf(dbgName, "dbg_openvr_%c_%u", isLeftHand ? 'L' : 'R', bIdx);

      IEntity* pDbg = gEnv->pEntitySystem->FindEntityByName(dbgName);
      if (!pDbg)
      {
        SEntitySpawnParams sp;
        sp.pClass = gEnv->pEntitySystem->GetClassRegistry()->FindClass("BasicEntity");
        sp.sName = dbgName;
        pDbg = gEnv->pEntitySystem->SpawnEntity(sp);
        if (pDbg)
        {
          pDbg->LoadGeometry(0, "%ENGINE%/EngineAssets/Objects/primitive_box.cgf");
        }
      }

      if (pDbg)
      {
        pDbg->SetWorldTM(Matrix34::Create(Vec3(0.01f), qWorld[bIdx], pWorld[bIdx]));
      }
    }
  }

  IAnimationOperatorQueuePtr pOperatorQueue;
  if (!CryCreateClassInstanceForInterface(cryiidof<IAnimationOperatorQueue>(), pOperatorQueue))
    return false;

  const BoneMapEntry* pMap = isLeftHand ? kLeftMap : kRightMap;
  const size_t mapCount = isLeftHand ? CRY_ARRAY_COUNT(kLeftMap) : CRY_ARRAY_COUNT(kRightMap);
  int appliedCount = 0;

  // 手动切换以下 1 行即可测试 6 种基变换（+90/-90 X/Y/Z）：
  //const Quat basis = Quat::CreateIdentity();
  // const Quat basis = Quat::CreateRotationX(DEG2RAD(90.0f));
  // const Quat basis = Quat::CreateRotationX(DEG2RAD(-90.0f));
  // const Quat basis = Quat::CreateRotationY(DEG2RAD(90.0f));
  // const Quat basis = Quat::CreateRotationY(DEG2RAD(-90.0f));
   const Quat basis = Quat::CreateRotationZ(DEG2RAD(90.0f));
  // const Quat basis = Quat::CreateRotationZ(DEG2RAD(-90.0f));
  const Quat basisInv = basis.GetInverted();

  for (size_t i = 0; i < mapCount; ++i)
  {
    const uint32 boneIdx = pMap[i].openVRBone;
    if (boneIdx >= skel.boneCount)
      continue;
    const int16 jointId = rDefaultSkeleton.GetJointIDByName(pMap[i].jointName);
    if (jointId < 0)
      continue;

    const Quat qRef = skel.refOrientations[boneIdx].GetNormalized();
    const Quat qLive = skel.orientations[boneIdx].GetNormalized();
    const Quat qDeltaVR = (qRef.GetInverted() * qLive).GetNormalized();
    const Quat qDelta = (basis * qDeltaVR * basisInv).GetNormalized();

    pOperatorQueue->PushOrientation(
      jointId,
      IAnimationOperatorQueue::eOp_AdditiveRelative,
      qDelta);
    if (doLog && i == 0)
    {
      CryLogAlways("[HandSkel] %s %s (bone %u): deltaRot=(%.3f,%.3f,%.3f,%.3f)",
        handLabel, pMap[i].jointName, boneIdx,
        qDelta.w, qDelta.v.x, qDelta.v.y, qDelta.v.z);
    }
    ++appliedCount;
  }

  if (appliedCount > 0)
  {
    pSkelAnim->PushPoseModifier(20, pOperatorQueue, "VRHandSkeleton");
    if (doLog)
      CryLogAlways("[HandSkel] %s: applied %d/%u joints (level=%u)", handLabel, appliedCount, (unsigned)mapCount, skel.trackingLevel);
    return true;
  }
  if (doLog)
  {
    static bool s_dumpedJoints[2] = { false, false };
    CryLogAlways("[HandSkel] %s: appliedCount=0 (joint names did not match)", handLabel);
    if (!s_dumpedJoints[handIdx])
    {
      s_dumpedJoints[handIdx] = true;
      const uint32 jc = rDefaultSkeleton.GetJointCount();
      CryLogAlways("[HandSkel] %s actual joint count: %u", handLabel, jc);
      for (uint32 j = 0; j < jc; ++j)
      {
        CryLogAlways("[HandSkel]   [%u] %s", j, rDefaultSkeleton.GetJointNameByID(j));
      }
    }
  }
  return false;
}

void CVRPlayerAnimator::ClearDebugCubes()
{
  if (!gEnv || !gEnv->pEntitySystem)
    return;

  for (char side : { 'L', 'R' })
  {
    for (uint32 bIdx = 0; bIdx < CryVR::OpenVR::SOpenVRHandSkeleton::MaxBones; ++bIdx)
    {
      char dbgName[64];
      cry_sprintf(dbgName, "dbg_openvr_%c_%u", side, bIdx);
      if (IEntity* pDbg = gEnv->pEntitySystem->FindEntityByName(dbgName))
      {
        gEnv->pEntitySystem->RemoveEntity(pDbg->GetId(), true);
      }
    }
  }
}
