// Copyright 2017-2020 Crytek GmbH / Crytek Group. All rights reserved.
#pragma once

#include <CrySystem/ILog.h>

namespace Cry::DefaultComponents
{
class CInputComponent;
}

struct IUIElement;

class CPlayerUI
{
public:
	~CPlayerUI();
	void Initialize(Cry::DefaultComponents::CInputComponent* pInputComponent);
	void Update(float frameTime);
	void OutputLog(const char* msg);
	void UpdateDebugUI(const char* text);
	void LogToUI(const char* msg);

private:
	class CPlayerLogCallback final : public ILogCallback
	{
	public:
		explicit CPlayerLogCallback(CPlayerUI* pPlayerUI) : m_pPlayerUI(pPlayerUI) {}
		void OnWriteToConsole(const char* sText, bool bNewLine) override;
		void OnWriteToFile(const char* sText, bool bNewLine) override {}

	private:
		CPlayerUI* m_pPlayerUI = nullptr;
	};

	IUIElement* m_pHealthbarUI = nullptr;
	IUIElement* m_pOutputUI = nullptr;
	bool m_bLogUIActive = true;
	CPlayerLogCallback* m_pLogCallback = nullptr;
};
