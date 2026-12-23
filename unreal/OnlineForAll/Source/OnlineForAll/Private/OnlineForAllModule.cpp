#include "Misc/ConfigCacheIni.h"
#include "Modules/ModuleManager.h"
#include "OnlineForAllSettings.h"
#include "OnlineForAllTypes.h"

THIRD_PARTY_INCLUDES_START
#include "ofa/types.h"
THIRD_PARTY_INCLUDES_END

static_assert(static_cast<uint8>(EOFAError::ConnectionLost) == static_cast<uint8>(ofa::Error::ConnectionLost), "EOFAError and ofa::Error must have the same numbers");
static_assert(static_cast<uint8>(EOFAError::HostLeft) == static_cast<uint8>(ofa::Error::HostLeft), "EOFAError and ofa::Error must have the same numbers");

class FOnlineForAllModule : public IModuleInterface
{
	virtual void StartupModule() override
	{
		// the Voice module of Unreal reads this when it starts, and it is off by default
		if (GConfig && GetDefault<UOnlineForAllSettings>()->bVoice)
		{
			GConfig->SetBool(TEXT("Voice"), TEXT("bEnabled"), true, GEngineIni);
		}
	}
};

IMPLEMENT_MODULE(FOnlineForAllModule, OnlineForAll)
