// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#pragma once

#include <cstring>
#include <CryMath/Cry_Vector3.h>
#include <CryEntitySystem/IEntityComponent.h>
#include <CryMath/Cry_Quat.h>

#include <DefaultComponents/Input/InputComponent.h>
#include <DefaultComponents/Audio/ListenerComponent.h>
#include <CryAnimation/ICryAnimation.h>
#include <CrySystem/VR/IHMDDevice.h>

#include "CVRUIInteractor.h"
#include "CVRPlayerInput.h"
#include "CVRPlayerAnimator.h"
#include "CVRPlayerHands.h"
#include "CPlayerUI.h"

////////////////////////////////////////////////////////
// Represents a player participating in gameplay
////////////////////////////////////////////////////////
class CPlayerComponent final : public IEntityComponent
{
	enum class EInputFlagType
	{
		Hold,
		Toggle
	};

public:
	enum class EInputFlag : uint8
	{
		MoveLeft = 1 << 0,
		MoveRight = 1 << 1,
		MoveForward = 1 << 2,
		MoveBack = 1 << 3,
		Jump = 1 << 4
	};

	static constexpr EEntityAspects InputAspect = eEA_GameClientD;

public:
	CPlayerComponent() = default;
	virtual ~CPlayerComponent();

	void OutputToUI(const char* text);

	// IEntityComponent
	virtual void Initialize() override;

	virtual Cry::Entity::EventFlags GetEventMask() const override;
	virtual void ProcessEvent(const SEntityEvent& event) override;

	virtual bool NetSerialize(TSerialize ser, EEntityAspects aspect, uint8 profile, int flags) override;
	virtual NetworkAspectType GetNetSerializeAspectMask() const override { return InputAspect; }
	// ~IEntityComponent

	// Reflect type to set a unique identifier for this component
	static void ReflectType(Schematyc::CTypeDesc<CPlayerComponent>& desc)
	{
		desc.SetGUID("{63F4C0C6-32AF-4ACB-8FB0-57D45DD14725}"_cry_guid);
	}

	void OnReadyForGameplayOnServer();
	bool IsLocalClient() const { return (m_pEntity->GetFlags() & ENTITY_FLAG_LOCAL_PLAYER) != 0; }

protected:
	void Revive(const Matrix34& transform);
	void HandleInputFlagChange(CEnumFlags<EInputFlag> flags, const CEnumFlags<EActionActivationMode> activationMode, EInputFlagType type = EInputFlagType::Hold);

	// Called when this entity becomes the local player, to create client specific setup such as the Camera
	void InitializeLocalPlayer();

	// HMD控制器移动功能
	Vec2 GetLeftControllerStickInput() const { return m_vrInput.GetLeftControllerStickInput(); }
	Vec2 GetRightControllerStickInput() const { return m_vrInput.GetRightControllerStickInput(); }
	bool IsHMDActive() const { return m_vrInput.IsHMDActive(); }

	// OpenVR 控制器角色映射
	void UpdateOpenVRControllerMapping() { m_vrInput.UpdateOpenVRControllerMapping(); }
	EHmdController GetLeftHandController() const { return m_vrInput.GetLeftHandController(); }
	EHmdController GetRightHandController() const { return m_vrInput.GetRightHandController(); }

	// 输出实体骨骼关节信息（调试用）
	void DumpEntitySkeletonJoints(const char* entityName);

	// Start remote method declarations
protected:
	// Parameters to be passed to the RemoteReviveOnClient function
	struct RemoteReviveParams
	{
		// Called once on the server to serialize data to the other clients
		// Then called once on the other side to deserialize
		void SerializeWith(TSerialize ser)
		{
			// Serialize the position with the 'wrld' compression policy
			ser.Value("pos", position, 'wrld');
			// Serialize the rotation with the 'ori0' compression policy
			ser.Value("rot", rotation, 'ori0');
		}

		Vec3 position;
		Quat rotation;
	};
	// Remote method intended to be called on all remote clients when a player spawns on the server
	bool RemoteReviveOnClient(RemoteReviveParams&& params, INetChannel* pNetChannel);

protected:
	bool m_isAlive = false;
	bool m_localPlayerInitialized = false;
	bool m_localInitDeferredLogged = false;
	enum class EHandMode : uint8
	{
		ControllerGrip = 0,     // A: 控制器模型 + Mannequin Grip
		HandGrip = 1,           // B: 手部模型 + Mannequin Grip
		HandOpenVRSkeleton = 2, // C: 手部模型 + OpenVR 手部骨架
	};
	EHandMode m_handMode = EHandMode::ControllerGrip;
	struct SLeftHandMannequin;
	SLeftHandMannequin* m_pLeftHandMannequin = nullptr;
	void UpdateLeftHandMannequin(float frameTime, float grip);
	void ResetLeftHandMannequin();
	struct SRightHandMannequin;
	SRightHandMannequin* m_pRightHandMannequin = nullptr;
	void UpdateRightHandMannequin(float frameTime, float grip);
	void ResetRightHandMannequin();
	IEntity* m_pLeftHandEntity = nullptr;
	IEntity* m_pRightHandEntity = nullptr;
	Vec3 m_sandboxCameraOffset = ZERO;
	bool m_sandboxCameraFollowActive = false;

	Cry::DefaultComponents::CInputComponent* m_pInputComponent = nullptr;
	Cry::Audio::DefaultComponents::CListenerComponent* m_pAudioListenerComponent = nullptr;

	CEnumFlags<EInputFlag> m_inputFlags;
	Vec2 m_mouseDeltaRotation = ZERO;

	// body yaw applied by right-stick turning
	float m_bodyYaw = 0.0f;
	float m_targetBodyYaw = 0.0f;
	float m_prevYaw = 0.0f;

	// OpenVR 控制器角色映射
	CVRPlayerInput m_vrInput;
	CVRPlayerAnimator m_vrAnimator;

	// 控制器断连恢复
	bool m_wasAnyControllerConnected = false;
	bool IsControllerMappingInitialized() const { return m_vrInput.IsControllerMappingInitialized(); }

	CVRPlayerHands m_vrHands;
	CVRUIInteractor m_vrUIInteractor;

	CPlayerUI m_playerUI;
};
