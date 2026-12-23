// Two sessions in one program, over real sockets: proves that the C# file and the DLL agree. Run by tools/test_csharp.ps1.
using System;
using System.Collections.Generic;
using System.Threading;
using OnlineForAll;

internal static class Check
{
	private static readonly List<string> Seen = new List<string>();

	private static bool Until(Session a, Session b, Func<bool> done)
	{
		DateTime end = DateTime.UtcNow.AddSeconds(8);
		while (DateTime.UtcNow < end)
		{
			a.Update(); b.Update();
			Event e;
			while (a.Poll(out e)) { Note("host", e); }
			while (b.Poll(out e)) { Note("guest", e); }
			if (done()) { return true; }
			Thread.Sleep(5);
		}
		return false;
	}
	private static void Note(string who, Event e) { Seen.Add(who + " " + e.Type + " " + e.PlayerName + " " + e.Text + " " + BitConverter.ToString(e.Data) + (e.Type == EventType.Chat && e.Volume < 1 ? " far" : "")); }
	private static bool Has(string line) { return Seen.Exists(delegate(string s) { return s.Contains(line); }); }
	private static void Must(bool ok, string what) { Console.WriteLine((ok ? "ok    " : "FAIL  ") + what); if (!ok) { foreach (string s in Seen) { Console.WriteLine("      " + s); } Environment.Exit(1); } }

	private static void Main()
	{
		Config c = new Config();
		c.GameId = "ofa-csharp-check";
		c.FirstPort = 47900;
		using (Session host = new Session(c))
		using (Session guest = new Session(c))
		{
			ulong guestId = Session.PlayerId(Session.MakeSecret());
			LobbySettings s = new LobbySettings();
			s.Name = "Perché no";
			s.Password = "segreta";
			Must(host.Host(s, 1, "Anna") == Error.None && host.Code.Length == 6, "host, code");
			Must(guest.Search("") == Error.None && Until(host, guest, delegate { return guest.GetListings().Count == 1; }), "found");
			Listing found = guest.GetListings()[0];
			Must(found.Name == "Perché no" && found.HasPassword && found.MaxPlayers == 10 && found.IsJoinable, "listing");
			Must(guest.Join(found.Address, guestId, "Bruno", "segreta") == Error.None && Until(host, guest, delegate { return guest.IsActive && host.GetMembers().Count == 2; }), "joined with password");
			Member me = guest.GetMembers()[1];
			Must(me.Id == guestId && me.Name == "Bruno" && me.IsConnected && !me.IsHost && guest.GetMembers()[0].IsHost, "members");
			host.SetPresence(1, 0, 0, 0, true);
			host.SetPresence(guestId, 9, 0, 0, true);
			guest.Chat(Channel.Nearby, "però", 0, Loudness.Normal);
			Must(Until(host, guest, delegate { return Has("host Chat Bruno però  far"); }), "nearby chat, lower with the distance");
			host.StartMatch("mappa 3");
			host.Send(0, 7, new byte[] { 1, 2, 255 }, true);
			Must(Until(host, guest, delegate { return Has("guest MatchStarted  mappa 3") && Has("01-02-FF"); }), "match and message of the game");
			host.Kick(guestId);
			Must(Until(host, guest, delegate { return Has("guest Left") && !guest.IsActive; }), "kick");
		}
		Console.WriteLine("C# OK");
	}
}
