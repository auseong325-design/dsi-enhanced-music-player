using System;
using System.Collections.Generic;
using System.Net;

namespace DsiMusic.Wifi;

internal sealed record Adapter(string Name, IPAddress Address, IPAddress Mask)
{
    public override string ToString() => $"{Name}  ·  {Address}";
}

internal sealed record RemoteEntry(string Name, bool Directory, long Size);
internal enum Transport : byte { Toggle = 1, Previous, Next, Back10, Ahead10, Quieter, Louder, Mute, Repeat, Shuffle }
// Control 11/12 carry a 32-bit value. Players before 0.54 reject them and the
// link repeats the relative commands instead (Direct=false).
internal enum Absolute : byte { Seek = 11, Volume = 12 }

// All snapshot values remain valid after the callback. Notifications may arrive on a worker.
internal sealed record LinkView(
    bool Listening, bool Connected, bool Paired, string State, string Peer, string Track,
    string Artist, string Playback, uint PositionMs, uint DurationMs, string Folder,
    IReadOnlyList<RemoteEntry> Entries, string Transfer, long Completed, long Total,
    long BytesPerSecond, int Pending, string Inbox, bool Busy, string LastResult, bool Listing=false,
    string? ThemeId=null, byte PlayState=0, byte Repeat=0, bool Shuffle=false, int Volume=0, bool? Direct=null)
{
    internal const int Mute = -41, Loudest = 0;
}

internal interface IDeviceLink : IDisposable
{
    event Action<LinkView>? Changed;
    LinkView View { get; }
    IReadOnlyList<Adapter> Adapters();
    void Pair(string root);
    void Start(Adapter adapter);
    void Stop();
    void Browse(string folder); // root is empty, otherwise e.g. "music" or "music/Album"
    void Send(string[] localFiles,string target, IReadOnlyCollection<string>? photoResults=null); // target auto/music/photo/video/books/documents/inbox
    void Receive(RemoteEntry[] entries); // from current folder into the local inbox
    void Control(Transport command);
    // Latest value wins: a slider may call these for every mouse move.
    void Seek(uint milliseconds) => throw new NotSupportedException();
    void SetVolume(int decibels) => throw new NotSupportedException(); // -41 = mute .. 0
    void ApplyTheme(string id);
    void Tracks(RemoteEntry[] entries, bool play);
    void Cancel(); // stop the current transfer and clear queued tasks
    void SetInbox(string folder);
}
