#include "ofa/types.h"

namespace ofa
{
const char* ToString(Error error)
{
	switch (error)
	{
	case Error::None: return "None";
	case Error::InvalidArgument: return "InvalidArgument";
	case Error::InvalidState: return "InvalidState";
	case Error::NotHost: return "NotHost";
	case Error::NetworkUnavailable: return "NetworkUnavailable";
	case Error::Timeout: return "Timeout";
	case Error::VersionMismatch: return "VersionMismatch";
	case Error::LobbyFull: return "LobbyFull";
	case Error::WrongPassword: return "WrongPassword";
	case Error::Banned: return "Banned";
	case Error::Kicked: return "Kicked";
	case Error::AlreadyInLobby: return "AlreadyInLobby";
	case Error::NotFound: return "NotFound";
	case Error::MatchInProgress: return "MatchInProgress";
	case Error::RateLimited: return "RateLimited";
	case Error::Rejected: return "Rejected";
	case Error::HostLeft: return "HostLeft";
	case Error::Flood: return "Flood";
	case Error::Protocol: return "Protocol";
	case Error::NotAllowed: return "NotAllowed";
	case Error::SendFailed: return "SendFailed";
	case Error::Cancelled: return "Cancelled";
	case Error::AuthFailed: return "AuthFailed";
	case Error::NotReady: return "NotReady";
	case Error::ConnectionLost: return "ConnectionLost";
	}
	return "Unknown";
}
}
