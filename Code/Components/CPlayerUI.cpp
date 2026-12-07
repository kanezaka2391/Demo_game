// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#include "StdAfx.h"
#include "CPlayerUI.h"

#include <CrySystem/Scaleform/IFlashUI.h>
#include <DefaultComponents/Input/InputComponent.h>

CPlayerUI::~CPlayerUI()
{
	if (gEnv->pLog && m_pLogCallback) {
		gEnv->pLog->RemoveCallback(m_pLogCallback);
		delete m_pLogCallback;
		m_pLogCallback = nullptr;
	}
}

void CPlayerUI::Initialize(Cry::DefaultComponents::CInputComponent* pInputComponent)
{
	if (gEnv->pFlashUI) {
		m_pHealthbarUI = gEnv->pFlashUI->GetUIElement("Healthbar");
		if (m_pHealthbarUI) {
			if (m_pHealthbarUI->GetInstances()->GetCount() > 0)
				m_pHealthbarUI = m_pHealthbarUI->GetInstances()->Next();
			m_pHealthbarUI->SetVisible(false);
			CryLog("Healthbar UI loaded (Hidden by default)");
		}

		m_pOutputUI = gEnv->pFlashUI->GetUIElement("Output");
		if (m_pOutputUI) {
			if (m_pOutputUI->GetInstances()->GetCount() > 0)
				m_pOutputUI = m_pOutputUI->GetInstances()->Next();
			m_pOutputUI->SetVisible(false);
			m_bLogUIActive = false;
			CryLogAlways("VR Debug Console Initialized (Hidden).");
		}
	}

	m_pLogCallback = new CPlayerLogCallback(this);
	if (gEnv->pLog && m_bLogUIActive) {
		gEnv->pLog->AddCallback(m_pLogCallback);
		CryLogAlways("Log callback created and attached.");
	}

	if (!pInputComponent)
		return;

	pInputComponent->RegisterAction("player", "open_console", [](int activationMode, float value) {
		if (activationMode == eAAM_OnPress && gEnv && gEnv->pConsole)
			gEnv->pConsole->ShowConsole(true);
	});
	pInputComponent->BindAction("player", "open_console", eAID_KeyboardMouse, EKeyId::eKI_F1);

	pInputComponent->RegisterAction("player", "toggle_log_ui", [this](int activationMode, float value) {
		if (activationMode == eAAM_OnPress && m_pOutputUI) {
			m_bLogUIActive = !m_bLogUIActive;
			CryLogAlways("[UI Toggle] State: %s", m_bLogUIActive ? "ACTIVE" : "INACTIVE");
			if (m_bLogUIActive) {
				m_pOutputUI->SetVisible(true);
				if (m_pLogCallback)
					gEnv->pLog->AddCallback(m_pLogCallback);
				if (m_pHealthbarUI)
					m_pHealthbarUI->SetVisible(true);
				if (auto *pCVar = gEnv->pConsole->GetCVar("con_display_last_messages"))
					pCVar->Set(4);
				if (auto *pCVar = gEnv->pConsole->GetCVar("con_display_last_messages_max"))
					pCVar->Set(5);
			} else {
				if (m_pLogCallback)
					gEnv->pLog->RemoveCallback(m_pLogCallback);
				m_pOutputUI->SetVisible(false);
				if (m_pHealthbarUI)
					m_pHealthbarUI->SetVisible(false);
				if (auto *pCVar = gEnv->pConsole->GetCVar("con_display_last_messages"))
					pCVar->Set(0);
				if (auto *pCVar = gEnv->pConsole->GetCVar("con_display_last_messages_max"))
					pCVar->Set(0);
				if (auto *pCVar = gEnv->pConsole->GetCVar("con_display_last_messages_time"))
					pCVar->Set(0);
				if (auto *pCVar = gEnv->pConsole->GetCVar("r_displayinfo"))
					pCVar->Set(0);
				gEnv->pConsole->ExecuteString("cls");
			}
		}
	});
	pInputComponent->BindAction("player", "toggle_log_ui", eAID_KeyboardMouse, EKeyId::eKI_F2);
}

void CPlayerUI::Update(float frameTime)
{
	if (m_pHealthbarUI) {
		if (!m_bLogUIActive && m_pHealthbarUI->IsVisible()) {
			m_pHealthbarUI->SetVisible(false);
		} else if (m_bLogUIActive && m_pHealthbarUI->IsVisible()) {
			auto pPlayer = m_pHealthbarUI->GetFlashPlayer();
			if (pPlayer) {
				pPlayer->Advance(frameTime);
				pPlayer->Render();
			}
		}
	}
	if (m_pOutputUI) {
		if (!m_bLogUIActive && m_pOutputUI->IsVisible()) {
			m_pOutputUI->SetVisible(false);
		} else if (m_bLogUIActive && m_pOutputUI->IsVisible()) {
			auto pPlayer = m_pOutputUI->GetFlashPlayer();
			if (pPlayer) {
				pPlayer->Advance(frameTime);
				pPlayer->Render();
			}
		}
	}
}

void CPlayerUI::UpdateDebugUI(const char* text)
{
	if (m_pOutputUI && m_bLogUIActive) {
		SUIArguments args;
		args.AddArgument(text);
		m_pOutputUI->CallFunction("_global.UpdateLogText", args);
	}
}

void CPlayerUI::LogToUI(const char* msg)
{
	CryLogAlways("%s", msg);
	if (m_pOutputUI && m_bLogUIActive) {
		SUIArguments args;
		args.AddArgument(msg);
		m_pOutputUI->CallFunction("_global.UpdateLogText", args);
	}
}

void CPlayerUI::OutputLog(const char* text)
{
	if (!m_bLogUIActive || !m_pOutputUI)
		return;
	static bool s_isUpdating = false;
	if (s_isUpdating)
		return;
	static float s_lastOutputTime = 0.0f;
	float currentTime = gEnv->pTimer->GetCurrTime();
	if (currentTime - s_lastOutputTime < 0.016f)
		return;
	s_lastOutputTime = currentTime;
	s_isUpdating = true;
	SUIArguments args;
	args.AddArgument(text);
	m_pOutputUI->CallFunction("_global.UpdateLogText", args);
	s_isUpdating = false;
}

void CPlayerUI::CPlayerLogCallback::OnWriteToConsole(const char* sText, bool bNewLine)
{
	static bool s_isLogging = false;
	if (s_isLogging)
		return;
	s_isLogging = true;
	if (m_pPlayerUI) {
		string msg = sText;
		if (bNewLine)
			msg += "\n";
		m_pPlayerUI->OutputLog(msg.c_str());
	}
	s_isLogging = false;
}
