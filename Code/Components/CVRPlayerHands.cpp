// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#include "StdAfx.h"
#include "CVRPlayerHands.h"

#include <cstring>

#include <CryEntitySystem/IEntity.h>
#include <CryPhysics/physinterface.h>
#include <CryRenderer/IRenderAuxGeom.h>
#include <CryRenderer/IRenderer.h>

void CVRPlayerHands::Reset()
{
	if (gEnv && gEnv->pEntitySystem) {
		for (const char* rayName : { "VR_Ray_Left", "VR_Ray_Right" }) {
			if (IEntity* pRayEntity = gEnv->pEntitySystem->FindEntityByName(rayName))
				gEnv->pEntitySystem->RemoveEntity(pRayEntity->GetId(), true);
		}
	}
	m_grabLeft.Reset();
	m_grabRight.Reset();
}

bool CVRPlayerHands::UpdateGrabAndRay(IEntity* pCtrl, EHmdController ctrlId, const HmdTrackingState& ts,
	const IHmdController* pController, bool isLeftHand,
	Vec3& outHitPoint, bool& outHasHit)
{
	outHasHit = false;
	if (!pCtrl || !pController || !m_pPlayerEntity || !m_pUIInteractor)
		return false;
	if (!(ts.statusFlags & eHmdStatus_PositionTracked) || !(ts.statusFlags & eHmdStatus_OrientationTracked))
		return false;

	SVRHandGrabState& grabState = isLeftHand ? m_grabLeft : m_grabRight;
	Vec3 ctrlWorldPos = pCtrl->GetWorldPos();
	Quat ctrlWorldRot = pCtrl->GetWorldRotation();
	Vec3 ctrlForward = ctrlWorldRot * Vec3(0.0f, 1.0f, 0.0f);

	const bool gripPressed = pController->IsButtonPressed(ctrlId, eKI_Motion_OpenVR_Grip);
	const bool triggerPressed = pController->IsButtonPressed(ctrlId, eKI_Motion_OpenVR_Trigger);
	const bool gripJustPressed = gripPressed && !grabState.wasGripPressed;
	const bool triggerJustPressed = triggerPressed && !grabState.wasTriggerPressed;

	bool doRelease = false;
	if (grabState.currentGrabMode == SVRHandGrabState::EGrabMode::Relative) {
		doRelease = !gripPressed && grabState.wasGripPressed;
	}
	else if (grabState.currentGrabMode == SVRHandGrabState::EGrabMode::SnapToCenter) {
		// SnapToCenter is retained for compatibility but Trigger release is disabled.
	}

	grabState.wasGripPressed = gripPressed;
	grabState.wasTriggerPressed = triggerPressed;

	ray_hit hit;
	memset(&hit, 0, sizeof(hit));
	IPhysicalEntity* pSkipEnts[3];
	int nSkip = 0;
	if (m_pPlayerEntity->GetPhysicalEntity())
		pSkipEnts[nSkip++] = m_pPlayerEntity->GetPhysicalEntity();
	if (pCtrl->GetPhysicalEntity())
		pSkipEnts[nSkip++] = pCtrl->GetPhysicalEntity();
	IEntity* pCurGrabbed = gEnv->pEntitySystem->GetEntity(grabState.grabbedEntityId);
	if (pCurGrabbed && pCurGrabbed->GetPhysicalEntity())
		pSkipEnts[nSkip++] = pCurGrabbed->GetPhysicalEntity();

	const float maxRayDist = 10.0f;
	int objTypes = ent_rigid | ent_sleeping_rigid | ent_static | ent_living | ent_terrain;
	unsigned rwi_f = rwi_colltype_any | rwi_stop_at_pierceable;
	int numHits = gEnv->pPhysicalWorld->RayWorldIntersection(
		ctrlWorldPos, ctrlForward * maxRayDist, objTypes, rwi_f, &hit, 1, pSkipEnts, nSkip);
	const bool hasHit = (numHits > 0 && hit.dist > 0.0f);
	const Vec3 hitPoint = hasHit ? hit.pt : (ctrlWorldPos + ctrlForward * maxRayDist);
	outHasHit = hasHit;
	outHitPoint = hitPoint;

	IEntity* pRayHitEntity = hasHit && hit.pCollider
		? gEnv->pEntitySystem->GetEntityFromPhysics(hit.pCollider)
		: nullptr;
	const bool handHitEntity33 = m_pUIInteractor->Update(hit.pCollider, pRayHitEntity, ctrlWorldPos, ctrlForward, maxRayDist, triggerJustPressed);

	gEnv->pRenderer->GetIRenderAuxGeom()->DrawLine(
		ctrlWorldPos, isLeftHand ? ColorB(0, 180, 255, 255) : ColorB(255, 80, 80, 255),
		hitPoint, isLeftHand ? ColorB(0, 180, 255, 255) : ColorB(255, 80, 80, 255), 3.0f);

	const char* rayEntityName = isLeftHand ? "VR_Ray_Left" : "VR_Ray_Right";
	IEntity* pRayEntity = gEnv->pEntitySystem->GetEntity(grabState.pointerRayEntityId);
	if (!pRayEntity)
		pRayEntity = gEnv->pEntitySystem->FindEntityByName(rayEntityName);
	if (!pRayEntity) {
		CryLogAlways("[RaySpawn] Spawning new ray entity: %s", rayEntityName);
		SEntitySpawnParams spawnParams;
		spawnParams.pClass = gEnv->pEntitySystem->GetClassRegistry()->FindClass("BasicEntity");
		spawnParams.sName = rayEntityName;
		pRayEntity = gEnv->pEntitySystem->SpawnEntity(spawnParams);
		if (pRayEntity) {
			grabState.pointerRayEntityId = pRayEntity->GetId();
			pRayEntity->LoadGeometry(0, "% engine% / EngineAssets / Objects / primitive_pyramid.cgf");
			pCtrl->AttachChild(pRayEntity, SChildAttachParams(IEntity::ATTACHMENT_KEEP_TRANSFORMATION));
		}
	}

	if (pRayEntity) {
		if (grabState.grabbedEntityId == INVALID_ENTITYID) {
			pRayEntity->Hide(false);
			float rayLength = hasHit ? hit.dist : maxRayDist;
			Matrix34 localTM = Matrix34::CreateIdentity();
			localTM.SetScale(Vec3(0.015f, rayLength, 0.015f));
			localTM.SetTranslation(Vec3(0.0f, rayLength * 0.5f, 0.0f));
			pRayEntity->SetLocalTM(localTM);
			if (hasHit)
				gEnv->pRenderer->GetIRenderAuxGeom()->DrawSphere(hitPoint, 0.04f, ColorB(255, 255, 0, 200));
		}
		else {
			pRayEntity->Hide(true);
		}
	}

	if (grabState.grabbedEntityId == INVALID_ENTITYID) {
		if (gripJustPressed && hasHit && hit.pCollider) {
			IEntity* pTarget = gEnv->pEntitySystem->GetEntityFromPhysics(hit.pCollider);
			if (pTarget && pTarget != m_pPlayerEntity) {
				Vec3 objPos = pTarget->GetWorldPos();
				Quat objRot = pTarget->GetWorldRotation();
				Quat invCtrl = ctrlWorldRot.GetInverted();
				grabState.currentGrabMode = SVRHandGrabState::EGrabMode::Relative;
				grabState.grabLocalOffset = invCtrl * (objPos - ctrlWorldPos);
				grabState.grabLocalRotOffset = invCtrl * objRot;
				grabState.grabbedEntityId = pTarget->GetId();
				grabState.ResetHistory();
				grabState.AddHistory(ctrlWorldPos, gEnv->pTimer->GetCurrTime());
				IPhysicalEntity* pPhys = pTarget->GetPhysicalEntity();
				if (pPhys) {
					pe_params_pos p;
					p.iSimClass = 1;
					pPhys->SetParams(&p);
				}
				CryLogAlways("[Grab] %s grabbed '%s'", isLeftHand ? "Left" : "Right", pTarget->GetName());
			}
		}
	}
	else {
		IEntity* pGrabbed = gEnv->pEntitySystem->GetEntity(grabState.grabbedEntityId);
		if (!pGrabbed) {
			grabState.grabbedEntityId = INVALID_ENTITYID;
			return handHitEntity33;
		}
		Vec3 desiredPos = ctrlWorldPos + ctrlWorldRot * grabState.grabLocalOffset;
		Quat desiredRot = ctrlWorldRot * grabState.grabLocalRotOffset;
		IPhysicalEntity* pPhys = pGrabbed->GetPhysicalEntity();
		if (pPhys) {
			pe_params_pos p;
			p.pos = desiredPos;
			p.q = desiredRot;
			p.iSimClass = 1;
			pPhys->SetParams(&p);
		}
		pGrabbed->SetWorldTM(Matrix34::Create(Vec3(1.f), desiredRot, desiredPos));
		grabState.AddHistory(ctrlWorldPos, gEnv->pTimer->GetCurrTime());
		if (doRelease) {
			Vec3 throwVel = grabState.ComputeThrowVelocity() * 3.0f;
			if (pPhys) {
				pe_params_pos wakeUp;
				wakeUp.iSimClass = 2;
				pPhys->SetParams(&wakeUp);
				pe_action_set_velocity setVel;
				setVel.v = throwVel;
				setVel.w = m_pPlayerEntity->GetRotation() * ts.pose.angularVelocity;
				pPhys->Action(&setVel);
				CryLogAlways("[Throw] %s threw '%s' vel=(%.2f,%.2f,%.2f)",
					isLeftHand ? "Left" : "Right", pGrabbed->GetName(),
					throwVel.x, throwVel.y, throwVel.z);
			}
			grabState.grabbedEntityId = INVALID_ENTITYID;
		}
	}

	return handHitEntity33;
}
