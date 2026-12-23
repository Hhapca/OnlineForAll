// Copyright (c) 2026 Hhapca. MIT licence: see LICENSE in the OnlineForAll repository.
// OnlineForAll for C#: Unity, Godot .NET, MonoGame or a plain program. Copy this file and OnlineForAll.dll into the project.
// Written in old C# on purpose, so every engine can compile it.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

namespace OnlineForAll
{
	/// <summary>The same numbers as ofa::Error.</summary>
	public enum Error
	{
		None = 0, InvalidArgument, InvalidState, NotHost, NetworkUnavailable, Timeout, VersionMismatch, LobbyFull,
		WrongPassword, Banned, Kicked, AlreadyInLobby, NotFound, MatchInProgress, RateLimited, Rejected, HostLeft, Flood,
		Protocol, NotAllowed, SendFailed, Cancelled, AuthFailed, NotReady, ConnectionLost
	}

	public enum EventType
	{
		Joined = 0, JoinFailed, Left, Reconnecting, Reconnected, HostChanged, LobbyChanged, PlayerJoined, PlayerLeft,
		PlayerChanged, MatchStarted, MatchEnded, Chat, Voice, GameMessage, Refused, Reported, Suspicious
	}

	public enum Channel { All = 0, Team, Group, Nearby, Private }
	public enum Loudness { Whisper = 0, Normal, Shout }
	public enum LifeRule { Everyone = 0, Separated, OutMayListen }

	public class Config
	{
		public string GameId = "game";
		public uint GameVersion = 1;
		public ushort FirstPort = 0;
		public uint KeepPlaceMs = 60000;
		public bool HostMigration = false;
		public LifeRule LifeRule = LifeRule.Everyone;
		public bool HearOpponents = true;
		/// <summary>In the unit of the game; in Unity, metres.</summary>
		public double NearbyFull = 3, NearbyMax = 15;
	}

	public class LobbySettings
	{
		public string Name = "Lobby", Mode = "", Map = "", Password = "";
		public uint MaxPlayers = 10;
		public int Teams = 2;
		public bool IsPrivate = false, JoinDuringMatch = true, RequireReady = false;
	}

	public class Member
	{
		public ulong Id;
		public string Name;
		public int Team;
		public bool IsHost, IsBot, IsReady, IsConnected;
		public uint PingMs;
	}

	public class Listing
	{
		public ulong Id;
		public string Address, Name, Mode, Map;
		public uint Players, MaxPlayers, PingMs;
		public bool HasPassword, InMatch, IsJoinable;
	}

	public class Event
	{
		public EventType Type;
		public Error Error;
		public ulong Player, Other;
		public int Channel;
		public float Volume;
		public string Text, PlayerName;
		public byte[] Data;
		public int QuickId;
		public uint QuickValue;
	}

	/// <summary>One lobby, as host or as guest. Use it from one thread: Update every frame, then Poll until it says false.</summary>
	public sealed class Session : IDisposable
	{
		private IntPtr handle;

		public Session(Config c)
		{
			IntPtr id = Alloc(c.GameId);
			try
			{
				Native.Config n = new Native.Config();
				n.structSize = (uint)Marshal.SizeOf(typeof(Native.Config));
				n.gameId = id;
				n.gameVersion = c.GameVersion;
				n.firstPort = c.FirstPort;
				n.keepPlaceMs = c.KeepPlaceMs;
				n.hostMigration = c.HostMigration ? 1 : 0;
				n.lifeRule = (int)c.LifeRule;
				n.hearOpponents = c.HearOpponents ? 1 : 0;
				n.nearbyFull = c.NearbyFull;
				n.nearbyMax = c.NearbyMax;
				handle = Native.ofa_create(ref n);
			}
			finally { Marshal.FreeHGlobal(id); }
			if (handle == IntPtr.Zero) { throw new InvalidOperationException("OnlineForAll: no free port, or a wrong configuration."); }
		}

		~Session() { Close(); }
		public void Dispose() { Close(); GC.SuppressFinalize(this); }
		private void Close() { if (handle != IntPtr.Zero) { Native.ofa_destroy(handle); handle = IntPtr.Zero; } }

		/// <summary>16 secret bytes: make them once and keep them on the player's computer.</summary>
		public static byte[] MakeSecret() { byte[] s = new byte[16]; Native.ofa_make_secret(s); return s; }
		public static ulong PlayerId(byte[] secret)
		{
			if (secret == null || secret.Length != 16) { throw new ArgumentException("16 bytes are needed"); }
			return Native.ofa_player_id(secret);
		}
		public static string Version { get { return Read(Native.ofa_version()); } }

		public void Update() { Native.ofa_update(handle, Native.ofa_now_ms()); }

		public bool Poll(out Event e)
		{
			Native.Event n;
			e = null;
			if (Native.ofa_poll(handle, out n) == 0) { return false; }
			e = new Event();
			e.Type = (EventType)n.type;
			e.Error = (Error)n.error;
			e.Player = n.player;
			e.Other = n.other;
			e.Channel = n.channel;
			e.Volume = n.volume;
			e.Text = Read(n.text);
			e.PlayerName = Read(n.playerName);
			e.Data = new byte[n.dataSize];
			if (n.dataSize > 0) { Marshal.Copy(n.data, e.Data, 0, (int)n.dataSize); }
			e.QuickId = n.quickId;
			e.QuickValue = n.quickValue;
			return true;
		}

		public Error Host(LobbySettings s, ulong myId, string myName)
		{
			IntPtr name = Alloc(s.Name), mode = Alloc(s.Mode), map = Alloc(s.Map), password = Alloc(s.Password);
			try
			{
				Native.Lobby n = new Native.Lobby();
				n.structSize = (uint)Marshal.SizeOf(typeof(Native.Lobby));
				n.name = name; n.mode = mode; n.map = map; n.password = password;
				n.maxPlayers = s.MaxPlayers;
				n.teams = s.Teams;
				n.isPrivate = s.IsPrivate ? 1 : 0;
				n.joinDuringMatch = s.JoinDuringMatch ? 1 : 0;
				n.requireReady = s.RequireReady ? 1 : 0;
				return (Error)Native.ofa_host(handle, ref n, myId, Utf8(myName));
			}
			finally { Marshal.FreeHGlobal(name); Marshal.FreeHGlobal(mode); Marshal.FreeHGlobal(map); Marshal.FreeHGlobal(password); }
		}

		public Error Join(string address, ulong myId, string myName, string password) { return (Error)Native.ofa_join(handle, Utf8(address), myId, Utf8(myName), Utf8(password)); }
		public void Leave() { Native.ofa_leave(handle); }
		/// <summary>Public lobbies of the local network, or the one with this code.</summary>
		public Error Search(string code) { return (Error)Native.ofa_search(handle, Utf8(code)); }

		public List<Listing> GetListings()
		{
			List<Listing> all = new List<Listing>();
			uint count = Native.ofa_listing_count(handle);
			for (uint i = 0; i < count; ++i)
			{
				Native.Listing n;
				if (Native.ofa_get_listing(handle, i, out n) == 0) { continue; }
				Listing l = new Listing();
				l.Id = n.id;
				l.Address = Read(n.address); l.Name = Read(n.name); l.Mode = Read(n.mode); l.Map = Read(n.map);
				l.Players = n.players; l.MaxPlayers = n.maxPlayers; l.PingMs = n.pingMs;
				l.HasPassword = n.hasPassword != 0; l.InMatch = n.inMatch != 0; l.IsJoinable = n.isJoinable != 0;
				all.Add(l);
			}
			return all;
		}

		public List<Member> GetMembers()
		{
			List<Member> all = new List<Member>();
			uint count = Native.ofa_member_count(handle);
			for (uint i = 0; i < count; ++i)
			{
				Native.Member n;
				if (Native.ofa_get_member(handle, i, out n) == 0) { continue; }
				Member m = new Member();
				m.Id = n.id; m.Name = Read(n.name); m.Team = n.team; m.PingMs = n.pingMs;
				m.IsHost = n.isHost != 0; m.IsBot = n.isBot != 0; m.IsReady = n.isReady != 0; m.IsConnected = n.isConnected != 0;
				all.Add(m);
			}
			return all;
		}

		public bool IsActive { get { return Native.ofa_is_active(handle) != 0; } }
		public bool IsHost { get { return Native.ofa_is_host(handle) != 0; } }
		public ushort Port { get { return Native.ofa_port(handle); } }
		public string Code { get { return Read(Native.ofa_lobby_code(handle)); } }
		public ulong HostTime { get { return Native.ofa_host_time(handle); } }

		public Error SetReady(bool ready) { return (Error)Native.ofa_set_ready(handle, ready ? 1 : 0); }
		public Error SetTeam(int team) { return (Error)Native.ofa_set_team(handle, team); }
		public Error SetAttribute(string key, string value) { return (Error)Native.ofa_set_attribute(handle, Utf8(key), Utf8(value)); }
		public Error VoteKick(ulong player) { return (Error)Native.ofa_vote_kick(handle, player); }

		// host
		public Error MovePlayer(ulong player, int team) { return (Error)Native.ofa_move_player(handle, player, team); }
		public Error Balance() { return (Error)Native.ofa_balance(handle); }
		public Error Kick(ulong player) { return (Error)Native.ofa_kick(handle, player); }
		public Error Ban(ulong player) { return (Error)Native.ofa_ban(handle, player); }
		public Error AddBot(string name, int team, out ulong id) { return (Error)Native.ofa_add_bot(handle, Utf8(name), team, out id); }
		public Error RemoveBot(ulong bot) { return (Error)Native.ofa_remove_bot(handle, bot); }
		public Error StartMatch(string matchData) { return (Error)Native.ofa_start_match(handle, Utf8(matchData)); }
		public Error EndMatch() { return (Error)Native.ofa_end_match(handle); }
		/// <summary>Host: where a player is, for the nearby channel, and whether they are in play.</summary>
		public void SetPresence(ulong player, double x, double y, double z, bool alive) { Native.ofa_set_presence(handle, player, x, y, z, alive ? 1 : 0); }

		public Error Chat(Channel channel, string text, ulong to, Loudness loudness) { return (Error)Native.ofa_chat(handle, (byte)channel, Utf8(text), to, (int)loudness); }
		public Error Quick(Channel channel, ushort quickId, uint value) { return (Error)Native.ofa_quick(handle, (byte)channel, quickId, value); }
		public Error Voice(Channel channel, byte[] packet, Loudness loudness) { return (Error)Native.ofa_voice(handle, (byte)channel, packet, (uint)packet.Length, (int)loudness); }
		public void Mute(ulong player, bool text, bool voice) { Native.ofa_mute(handle, player, text ? 1 : 0, voice ? 1 : 0); }
		public Error Report(ulong player, string reason) { return (Error)Native.ofa_report(handle, player, Utf8(reason)); }
		/// <summary>From the host to one player, or to everybody with 0; from the others always to the host.</summary>
		public Error Send(ulong player, byte channel, byte[] data, bool reliable) { return (Error)Native.ofa_send(handle, player, channel, data, (uint)data.Length, reliable ? 1 : 0); }

		private static byte[] Utf8(string s)
		{
			byte[] text = Encoding.UTF8.GetBytes(s ?? "");
			byte[] ended = new byte[text.Length + 1];
			Array.Copy(text, ended, text.Length);
			return ended;
		}
		private static IntPtr Alloc(string s)
		{
			byte[] text = Utf8(s);
			IntPtr p = Marshal.AllocHGlobal(text.Length);
			Marshal.Copy(text, 0, p, text.Length);
			return p;
		}
		private static string Read(IntPtr p)
		{
			if (p == IntPtr.Zero) { return ""; }
			int length = 0;
			while (Marshal.ReadByte(p, length) != 0) { ++length; }
			byte[] text = new byte[length];
			Marshal.Copy(p, text, 0, length);
			return Encoding.UTF8.GetString(text);
		}
	}

	internal static class Native
	{
		private const string Dll = "OnlineForAll";

		[StructLayout(LayoutKind.Sequential)]
		internal struct Config
		{
			public uint structSize; public IntPtr gameId; public uint gameVersion; public ushort firstPort; public uint keepPlaceMs;
			public int hostMigration, lifeRule, hearOpponents; public double nearbyFull, nearbyMax;
		}
		[StructLayout(LayoutKind.Sequential)]
		internal struct Lobby
		{
			public uint structSize; public IntPtr name, mode, map, password; public uint maxPlayers;
			public int teams, isPrivate, joinDuringMatch, requireReady;
		}
		[StructLayout(LayoutKind.Sequential)]
		internal struct Member
		{
			public ulong id; public IntPtr name; public int team, isHost, isBot, isReady, isConnected; public uint pingMs;
		}
		[StructLayout(LayoutKind.Sequential)]
		internal struct Event
		{
			public int type, error; public ulong player, other; public int channel; public float volume;
			public IntPtr text, playerName, data; public uint dataSize; public int quickId; public uint quickValue;
		}
		[StructLayout(LayoutKind.Sequential)]
		internal struct Listing
		{
			public ulong id; public IntPtr address, name, mode, map; public uint players, maxPlayers, pingMs;
			public int hasPassword, inMatch, isJoinable;
		}

		private const CallingConvention C = CallingConvention.Cdecl;
		[DllImport(Dll, CallingConvention = C)] internal static extern IntPtr ofa_version();
		[DllImport(Dll, CallingConvention = C)] internal static extern void ofa_make_secret(byte[] secret);
		[DllImport(Dll, CallingConvention = C)] internal static extern ulong ofa_player_id(byte[] secret);
		[DllImport(Dll, CallingConvention = C)] internal static extern ulong ofa_now_ms();
		[DllImport(Dll, CallingConvention = C)] internal static extern IntPtr ofa_create(ref Config c);
		[DllImport(Dll, CallingConvention = C)] internal static extern void ofa_destroy(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern void ofa_update(IntPtr s, ulong now);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_poll(IntPtr s, out Event e);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_host(IntPtr s, ref Lobby l, ulong id, byte[] name);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_join(IntPtr s, byte[] address, ulong id, byte[] name, byte[] password);
		[DllImport(Dll, CallingConvention = C)] internal static extern void ofa_leave(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_search(IntPtr s, byte[] code);
		[DllImport(Dll, CallingConvention = C)] internal static extern uint ofa_listing_count(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_get_listing(IntPtr s, uint index, out Listing l);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_is_active(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_is_host(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern ushort ofa_port(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern IntPtr ofa_lobby_code(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern ulong ofa_host_time(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern uint ofa_member_count(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_get_member(IntPtr s, uint index, out Member m);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_set_ready(IntPtr s, int ready);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_set_team(IntPtr s, int team);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_set_attribute(IntPtr s, byte[] key, byte[] value);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_vote_kick(IntPtr s, ulong player);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_move_player(IntPtr s, ulong player, int team);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_balance(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_kick(IntPtr s, ulong player);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_ban(IntPtr s, ulong player);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_add_bot(IntPtr s, byte[] name, int team, out ulong id);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_remove_bot(IntPtr s, ulong bot);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_start_match(IntPtr s, byte[] data);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_end_match(IntPtr s);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_chat(IntPtr s, byte channel, byte[] text, ulong to, int loudness);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_quick(IntPtr s, byte channel, ushort id, uint value);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_voice(IntPtr s, byte channel, byte[] packet, uint size, int loudness);
		[DllImport(Dll, CallingConvention = C)] internal static extern void ofa_mute(IntPtr s, ulong player, int text, int voice);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_report(IntPtr s, ulong player, byte[] reason);
		[DllImport(Dll, CallingConvention = C)] internal static extern void ofa_set_presence(IntPtr s, ulong player, double x, double y, double z, int alive);
		[DllImport(Dll, CallingConvention = C)] internal static extern int ofa_send(IntPtr s, ulong player, byte channel, byte[] data, uint size, int reliable);
	}
}
