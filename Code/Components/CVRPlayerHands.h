// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#pragma once

#include <CryMath/Cry_Quat.h>
#include <CryMath/Cry_Vector3.h>
#include <CryEntitySystem/IEntity.h>
#include <CrySystem/VR/IHMDDevice.h>
#include "CVRUIInteractor.h"

struct IEntity;
struct IPhysicalEntity;
struct HmdTrackingState;
struct ray_hit;

struct SVRHandGrabState
{
	enum class EGrabMode { None, Relative, SnapToCenter };

	EntityId grabbedEntityId = INVALID_ENTITYID;
	EntityId pointerRayEntityId = INVALID_ENTITYID;
	EGrabMode currentGrabMode = EGrabMode::None;
	bool wasGripPressed = false;
	bool wasTriggerPressed = false;
	Vec3 grabLocalOffset = ZERO;
	Quat grabLocalRotOffset = IDENTITY;
	static const int HISTORY = 6;
	Vec3 posHistory[HISTORY];
	float timeHistory[HISTORY];
	int histIdx = 0;
	int histCount = 0;

	void ResetHistory() { histIdx = 0; histCount = 0; }
	void Reset()
	{
		grabbedEntityId = INVALID_ENTITYID;
		pointerRayEntityId = INVALID_ENTITYID;
		currentGrabMode = EGrabMode::None;
		wasGripPressed = false;
		wasTriggerPressed = false;
		grabLocalOffset = ZERO;
		grabLocalRotOffset = IDENTITY;
		ResetHistory();
	}
	void AddHistory(const Vec3& pos, float t)
	{
		posHistory[histIdx] = pos;
		timeHistory[histIdx] = t;
		histIdx = (histIdx + 1) % HISTORY;
		if (histCount < HISTORY) histCount++;
	}
	Vec3 ComputeThrowVelocity() const
	{
		if (histCount < 2) return ZERO;
		int newest = (histIdx - 1 + HISTORY) % HISTORY;
		int oldest = (histIdx - histCount + HISTORY) % HISTORY;
		float dt = timeHistory[newest] - timeHistory[oldest];
		if (dt < 0.001f) return ZERO;
		return (posHistory[newest] - posHistory[oldest]) / dt;
	}
};

class CVRPlayerHands
{
public:
	void Reset() { m_grabLeft.Reset(); m_grabRight.Reset(); }
	void SetContext(IEntity* pPlayerEntity, CVRUIInteractor* pUIInteractor)
	{
		m_pPlayerEntity = pPlayerEntity;
		m_pUIInteractor = pUIInteractor;
	}
	bool UpdateGrabAndRay(IEntity* pCtrl, EHmdController ctrlId, const HmdTrackingState& ts,
	                      const IHmdController* pController, bool isLeftHand,
	                      Vec3& outHitPoint, bool& outHasHit);

private:
	SVRHandGrabState m_grabLeft;
	SVRHandGrabState m_grabRight;
	IEntity* m_pPlayerEntity = nullptr;
	CVRUIInteractor* m_pUIInteractor = nullptr;
};
