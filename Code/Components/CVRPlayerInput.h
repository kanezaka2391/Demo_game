// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#pragma once

#include <CrySystem/VR/IHMDDevice.h>
#include <functional>

namespace Cry::DefaultComponents
{
class CInputComponent;
}

class CVRPlayerInput
{
public:
	void Initialize(Cry::DefaultComponents::CInputComponent* pInput, const std::function<void(int, int)>& handleInputFlagChange,
	                int moveLeft, int moveRight, int moveForward, int moveBack);
	void UpdateOpenVRControllerMapping();
	Vec2 GetLeftControllerStickInput() const;
	Vec2 GetRightControllerStickInput() const;
	bool IsHMDActive() const;

	EHmdController GetLeftHandController() const { return m_leftHandController; }
	EHmdController GetRightHandController() const { return m_rightHandController; }
	bool IsControllerMappingInitialized() const { return m_controllerMappingInitialized; }

private:
	EHmdController m_leftHandController = eHmdController_OpenVR_1;
	EHmdController m_rightHandController = eHmdController_OpenVR_2;
	bool m_controllerMappingInitialized = false;
};
