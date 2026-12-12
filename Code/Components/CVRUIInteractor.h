// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#pragma once

#include <CryMath/Cry_Vector3.h>
#include <CrySystem/Scaleform/IFlashPlayer.h>

#include <functional>

class IEntity;
struct IPhysicalEntity;

class CVRUIInteractor final : public IFSCommandHandler
{
public:
	~CVRUIInteractor();
	void Reset();

	bool Update(IPhysicalEntity* pCollider, IEntity* pHitEntity, const Vec3& rayOrigin, const Vec3& rayDirection, float maxRayDist, bool triggerJustPressed);
	void UpdateVisibility(bool leftHit, bool rightHit);
	void SetHumanHandsToggleCallback(const std::function<void()>& callback) { m_toggleHumanHands = callback; }
	void HandleFSCommand(const char* pCommand, const char* pArgs, void* pUserData = 0) override;

private:
	IFlashPlayer* m_pCachedFlashPlayer = nullptr;
	bool m_fsCommandHandlerRegistered = false;
	bool m_bRayCursorVisible = false;
	std::function<void()> m_toggleHumanHands;
};
