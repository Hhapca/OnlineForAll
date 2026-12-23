// What the pieces of code in the guides take for granted. Used only by check_docs.ps1.
#include "ofa/ofa.h"
#include <cstdio>

inline ofa::Bytes LoadFile(const char*) { return {}; }
inline void SaveFile(const char*, const ofa::Bytes&) {}
inline void ShowCode(const std::string&) {}
template <class... T> void DrawRow(const T&...) {}
template <class... T> void DrawPlayer(const T&...) {}
template <class... T> void Use(const T&...) {}
inline bool PlatformTicketIsGood(ofa::PlayerId, const ofa::Bytes&) { return true; }
inline bool HasRadio(ofa::PlayerId) { return true; }
inline bool IsInPlay(ofa::PlayerId) { return true; }
inline bool WallBetween(const ofa::Vec3&, const ofa::Vec3&) { return false; }
inline ofa::Vec3 MouthOf(ofa::PlayerId) { return {}; }
inline ofa::Vec3 HeadOf(ofa::PlayerId) { return {}; }
inline ofa::Vec3 ChestOf(ofa::PlayerId) { return {}; }
inline ofa::Vec3 DronePosition(ofa::PlayerId) { return {}; }
inline double Distance(const ofa::Vec3& a, const ofa::Vec3& b) { return (a - b).Length(); }
inline void Damage(uint64_t, int) {}
inline void Shoot(ofa::PlayerId) {}
inline void RedrawDoor(uint32_t) {}
constexpr uint16_t PhraseEnemyAt = 4;
constexpr uint32_t RoomKitchen = 2, TagHead = 1, TagBody = 2, ActionShoot = 1;

struct Context
{
	ofa::SessionConfig config;
	ofa::Session session{ ofa::OpenUdpSocket(0), config };
	ofa::LanDirectory directory{ ofa::OpenUdpSocket(0), "docs" };
	ofa::QuickMatch quick{ session, directory };
	ofa::Party party{ ofa::OpenUdpSocket(0), config };
	ofa::LocalPlayer me;
	ofa::LobbySettings lobby;
	ofa::Presence p;
	ofa::Event e;
	ofa::Bytes opusPacket;
	ofa::Vec3 origin, direction;
	ofa::PlayerId player = 2, shooter = 3;
	uint64_t now = 0, shotTime = 0;
};
