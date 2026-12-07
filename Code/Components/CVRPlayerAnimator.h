// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#pragma once

#include <CrySystem/VR/IHMDDevice.h>
#include <CryMath/Cry_Vector3.h>

struct IEntity;

class CVRPlayerAnimator
{
public:
	void UpdateHandAnimation(IEntity* pEnt, EHmdController ctrlId, float frameTime, bool isLeftHand, const IHmdController* pController);

private:
	float s_smoothGripL = 0.0f;
	float s_smoothGripR = 0.0f;
};
