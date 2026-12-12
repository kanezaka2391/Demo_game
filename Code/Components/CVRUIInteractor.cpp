// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#include "StdAfx.h"
#include "CVRUIInteractor.h"

#include <cstring>

#include <Cry3DEngine/IMaterial.h>
#include <CryRenderer/IRenderer.h>
#include <CryRenderer/IShader.h>
#include <CryRenderer/ITexture.h>
#include <CrySystem/Scaleform/IFlashPlayer.h>

namespace
{
IFlashPlayer* FindFlashPlayerFromEntity(IEntity* pEntity)
{
	if (!pEntity)
		return nullptr;

	IEntityRender* pEntityRender = pEntity->GetRenderInterface();
	if (!pEntityRender)
		return nullptr;

	for (int slot = 0; slot < pEntity->GetSlotCount(); ++slot)
	{
		IMaterial* pMaterial = pEntityRender->GetRenderMaterial(slot);
		if (!pMaterial)
			continue;

		for (int subIndex = -1; subIndex < pMaterial->GetSubMtlCount(); ++subIndex)
		{
			IMaterial* pSubMaterial = subIndex < 0 ? pMaterial : pMaterial->GetSafeSubMtl(subIndex);
			if (!pSubMaterial)
				continue;

			const SShaderItem& shaderItem = pSubMaterial->GetShaderItem();
			if (!shaderItem.m_pShaderResources)
				continue;

			for (int texSlot = 0; texSlot < EFTT_MAX; ++texSlot)
			{
				SEfResTexture* pTexture = shaderItem.m_pShaderResources->GetTexture((EEfResTextures)texSlot);
				IDynTextureSource* pDynTexSource = pTexture ? pTexture->m_Sampler.m_pDynTexSource : nullptr;
				IFlashPlayer* pFlashPlayer = pDynTexSource
					? (IFlashPlayer*)pDynTexSource->GetSourceTemp(IDynTextureSource::DTS_I_FLASHPLAYER)
					: nullptr;
				if (pFlashPlayer)
				{
					CryLogAlways("[FlashFind] Found Flash player on entity '%s'", pEntity->GetName());
					return pFlashPlayer;
				}
			}
		}
	}

	CryLogAlways("[FlashFind] No Flash player found on entity '%s'", pEntity->GetName());
	return nullptr;
}
}

CVRUIInteractor::~CVRUIInteractor()
{
	if (m_fsCommandHandlerRegistered && m_pCachedFlashPlayer)
	{
		m_pCachedFlashPlayer->SetFSCommandHandler(nullptr);
		m_fsCommandHandlerRegistered = false;
	}
}

bool CVRUIInteractor::Update(IPhysicalEntity* pCollider, IEntity* pHitEntity, const Vec3& rayOrigin, const Vec3& rayDirection, float maxRayDist, bool triggerJustPressed)
{
	if (!pCollider || !pHitEntity)
		return false;

	IMaterial* pHitMaterial = pHitEntity->GetMaterial();
	const bool hitEntity33 = strcmp(pHitEntity->GetName(), "Entity-33") == 0 ||
		(pHitMaterial && strstr(pHitMaterial->GetName(), "objects/test/crosshair"));
	if (!hitEntity33)
		return false;

	float u = 0.0f;
	float v = 0.0f;
	const int returnedEntityId = gEnv->pRenderer->GetDetailedRayHitInfo(
		pCollider, rayOrigin, rayDirection, maxRayDist, &u, &v);

	if (returnedEntityId >= 0)
	{
		if (!m_pCachedFlashPlayer)
			m_pCachedFlashPlayer = FindFlashPlayerFromEntity(pHitEntity);
		if (m_pCachedFlashPlayer)
		{
			if (!m_fsCommandHandlerRegistered)
			{
				m_pCachedFlashPlayer->SetFSCommandHandler(this);
				m_fsCommandHandlerRegistered = true;
			}
			const float flashV = v;
			SFlashVarValue args[3] = {
				SFlashVarValue(u),
				SFlashVarValue(flashV),
				SFlashVarValue(triggerJustPressed)
			};
			m_pCachedFlashPlayer->Invoke("root.SetRayCursorPos", args, 3);
			m_bRayCursorVisible = true;
			return true;
		}
	}

	return false;
}

void CVRUIInteractor::UpdateVisibility(bool leftHit, bool rightHit)
{
	if (!leftHit && !rightHit && m_bRayCursorVisible && m_pCachedFlashPlayer)
	{
		SFlashVarValue hideArgs[3] = { SFlashVarValue(-1.0f), SFlashVarValue(-1.0f), SFlashVarValue(false) };
		m_pCachedFlashPlayer->Invoke("root.SetRayCursorPos", hideArgs, 3);
		m_bRayCursorVisible = false;
	}
}

void CVRUIInteractor::HandleFSCommand(const char* pCommand, const char* pArgs, void* pUserData)
{
	if (!pCommand || strcmp(pCommand, "ButtonPressed") != 0)
		return;

	const char* buttonName = pArgs ? pArgs : "";
	if (strcmp(buttonName, "TestButton2") == 0)
	{
		if (m_toggleHumanHands)
			m_toggleHumanHands();
		CryLogAlways("[UIButton] TestButton2 toggled human hands");
		return;
	}

	if (strcmp(buttonName, "TestButton1") == 0)
	{
		if (gEnv && gEnv->pConsole)
		{
			const bool consoleVisible = gEnv->pConsole->GetStatus();
			gEnv->pConsole->ShowConsole(!consoleVisible);
			CryLogAlways("[UIButton] TestButton1 pressed, console %s", consoleVisible ? "hidden" : "shown");
		}
		return;
	}

	CryLogAlways("[UIButton] ButtonPressed received for '%s'", buttonName);
}
