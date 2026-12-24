// Keeps the connection of the song messages alive on one worker thread: looks
// for the DSi, paces the reports and starts over after a pulled cable, a sleep
// or a restart. The road itself is behind ISongRoad.
#nullable enable
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Threading;

namespace DSiMusic
{
    // Old: that player does not know these messages. Full: it has no memory for them now.
    internal enum RoadFault { None, Busy, Refused, Gone, Old, Full }

    /// <summary>One open way to a DSi.</summary>
    internal interface ISongRoad : IDisposable
    {
        /// <summary>Sends messages of Wire.Report bytes each and waits until they are over there.</summary>
        RoadFault Send(ReadOnlySpan<byte> reports);
        /// <summary>One waiting answer. False: none, or the road is gone.</summary>
        bool Receive(Span<byte> reply, out RoadFault fault);
        /// <summary>Set while answers wait.</summary>
        WaitHandle Arrived { get; }
        /// <summary>Messages that one Send takes. More than one: Send also asks for answers, without any message too.</summary>
        int Most => 1;
        SongPace Pace => SongPace.Cable;
        /// <summary>True: Send has to follow now. False: Arrived is set when it is time. hurry: something waits to be sent.</summary>
        bool Turn(bool hurry) => true;
        /// <summary>Wi-Fi, not the cable.</summary>
        bool Air => false;
    }
    internal interface ISongRoads
    {
        /// <summary>Null with None: nothing there.</summary>
        ISongRoad? Open(out RoadFault fault);
        /// <summary>A road that is to be used in the place of this one, open. Asked now and then.</summary>
        ISongRoad? Better(ISongRoad now) => null;
    }

    internal enum SongLinkState
    {
        Searching,  // no DSi with this function
        Refused,    // Windows or another program does not let us in
        Calling,    // there, but it has not answered yet
        Linked,
        Unsteady,   // it was there and did not take the messages
        Old,        // a player that does not know them
        Full        // no memory there
    }

    internal sealed class SongLink : IDisposable
    {
        private const int Look = 2000, Tries = 12;
        private readonly ISongRoads roads;
        private readonly SongSender sender;
        private readonly ConcurrentQueue<Action<long>> wishes = new();
        private readonly AutoResetEvent poke = new(false);
        private readonly Thread worker;
        private readonly Func<uint> localTime;
        private volatile bool looking, leaving, air;
        private volatile int state = (int)SongLinkState.Searching;
        private int noteWaits;
        private long sent, longest;
        private double progress;

        /// <summary>On the worker thread. Keep it short.</summary>
        public event Action<SongCommand>? Asked;
        /// <summary>The state is another one. On the worker thread.</summary>
        public event Action? Changed;

        public SongLinkState State => (SongLinkState)state;
        public bool KeepsNotes { get; private set; }
        /// <summary>The road in use is Wi-Fi.</summary>
        public bool OnAir => air;
        /// <summary>How much of the song is over there, 0 to 1.</summary>
        public double Progress => Volatile.Read(ref progress);
        /// <summary>A note is on its way and has not been answered.</summary>
        public bool NoteUnderWay => Volatile.Read(ref noteWaits) != 0;
        /// <summary>Messages sent and the longest time one took, for a look at a real device.</summary>
        public (long Sent, long LongestMs) Measured => (Interlocked.Read(ref sent), Interlocked.Read(ref longest));

        public SongLink(ISongRoads roads, string name, Func<uint>? localTime = null, int? firstSerial = null)
        {
            this.roads = roads;
            this.localTime = localTime ?? (() => (uint)Math.Clamp((DateTime.Now - new DateTime(2000, 1, 1)).TotalSeconds, 0, uint.MaxValue));
            sender = new(name, firstSerial);
            worker = new(Work) { IsBackground = true, Name = "Song link", Priority = ThreadPriority.AboveNormal };
            worker.Start();
        }

        /// <summary>Milliseconds of the clock that State takes.</summary>
        internal static long Now => Stopwatch.GetTimestamp() / (Stopwatch.Frequency / 1000);

        private void Wish(Action<long> wish) { wishes.Enqueue(wish); poke.Set(); }
        public void Song(string title, string artist, string album, string player) => Wish(_ => sender.Song(title, artist, album, player));
        public void Lyrics(IReadOnlyList<WireLine>? lines) => Wish(_ => sender.Lyrics(lines));
        public void Cover(ushort[]? pixels) => Wish(_ => sender.Cover(pixels));
        public void Status(SongStatus status, SongCan can, double ms, uint length, double rate, long at) =>
            Wish(_ => sender.State(status, can, ms, length, rate, at));
        /// <summary>This PC writes down what is heard, so the DSi does not.</summary>
        public void Counts(bool here) => Wish(_ => sender.Counts = here);
        /// <summary>False: there is no DSi, or the last note is still on its way.</summary>
        public bool Note(int colour, string text)
        {
            if (State != SongLinkState.Linked || Interlocked.CompareExchange(ref noteWaits, 1, 0) != 0) return false;
            Wish(_ => { if (!sender.Note(colour, text)) Answer(NoteResult.Lost); });
            return true;
        }
        /// <summary>Something was plugged in or out.</summary>
        public void LookNow() { looking = true; poke.Set(); }

        private void Answer(NoteResult result)
        {
            if (Interlocked.Exchange(ref noteWaits, 0) != 0) Asked?.Invoke(new(ReplyKind.NoteDone, (uint)result));
        }
        private void Enter(SongLinkState next)
        {
            if (Interlocked.Exchange(ref state, (int)next) != (int)next) Changed?.Invoke();
        }

        private void Work()
        {
            using var pause = new ShortWait();
            ISongRoad? road = null;
            long lookAt = 0, leaveAt = long.MaxValue;
            int failed = 0;
            byte[] report = new byte[Wire.Report], reply = new byte[Wire.Reply];
            void Use(ISongRoad which)
            {
                road = which;
                air = which.Air;
                sender.Pace = which.Pace;
                if (report.Length < which.Most * Wire.Report) report = new byte[which.Most * Wire.Report];
                failed = 0;
            }
            try
            {
                while (true)
                {
                    long now = Now;
                    while (wishes.TryDequeue(out var wish)) wish(now);
                    if (leaving)
                    {
                        leaveAt = Math.Min(leaveAt, now + 400);
                        if (road == null || !sender.Answered || sender.Done || now > leaveAt) return;
                        sender.Bye();
                    }
                    if (road == null)
                    {
                        if (now >= lookAt || looking)
                        {
                            looking = false;
                            var found = roads.Open(out var why);
                            lookAt = Now + Look;
                            if (found != null) Use(found);
                            if (road != null) { if (State != SongLinkState.Unsteady) Enter(SongLinkState.Calling); }
                            else Enter(After(why));
                            if (road != null) continue;
                        }
                        poke.WaitOne((int)Math.Clamp(lookAt - Now, 1, Look));
                        continue;
                    }

                    if (road.Air && (now >= lookAt || looking))
                    {
                        looking = false;
                        lookAt = now + Look;
                        if (roads.Better(road) is { } better)
                        {
                            road.Dispose();
                            Lose();
                            Use(better);
                            Enter(SongLinkState.Calling);
                            continue;
                        }
                    }

                    RoadFault fault;
                    while (road.Receive(reply, out fault))
                    {
                        bool command = sender.Received(reply, Now, out var asked);
                        KeepsNotes = sender.KeepsNotes;
                        if (sender.Answered) Enter(SongLinkState.Linked);
                        if (!command) continue;
                        if (asked.Kind == ReplyKind.NoteDone) Answer((NoteResult)asked.Value);
                        else if (asked.Kind != ReplyKind.None) Asked?.Invoke(asked);
                    }
                    if (fault == RoadFault.None)
                    {
                        if (sender.Overdue(Now, out _)) Answer(NoteResult.NoAnswer);
                        bool many = road.Most > 1;
                        int n = 0;
                        if (road.Turn(sender.Wait(Now) <= 0))
                        {
                            now = Now;
                            // Many arrive together, or the road is gone and everything starts over.
                            while (n < road.Most && sender.Next(now, localTime(), report.AsSpan(n * Wire.Report, Wire.Report)))
                            {
                                n++;
                                if (many) sender.Sent(true, now);
                            }
                            if (n > 0 || many) fault = road.Send(report.AsSpan(0, n * Wire.Report));
                            long after = Now;
                            if (after - now > Interlocked.Read(ref longest)) Interlocked.Exchange(ref longest, after - now);
                            if (n > 0 && !many) sender.Sent(fault == RoadFault.None, after);
                            if (fault == RoadFault.None)
                            {
                                failed = 0;
                                Interlocked.Add(ref sent, n);
                                if (many) { Volatile.Write(ref progress, sender.Share); continue; }
                            }
                            else if (fault == RoadFault.Busy && ++failed < Tries)
                            {
                                // Not taken this time. The same one again, a little later each time.
                                if (leaving) return;
                                poke.WaitOne(Math.Min(10 << Math.Min(failed, 5), 300));
                                continue;
                            }
                        }
                    }
                    if (fault != RoadFault.None)
                    {
                        road.Dispose();
                        road = null;
                        lookAt = Now + (fault == RoadFault.Gone ? 300 : Look);
                        Lose();
                        Enter(After(fault));
                        if (leaving) return;
                        continue;
                    }
                    Volatile.Write(ref progress, sender.Share);
                    // The turn of a road that takes many is told by Arrived.
                    int wait = sender.Wait(Now);
                    pause.Wait(wait <= 0 && road.Most > 1 ? 250 : wait, poke, road.Arrived);
                }
            }
            finally
            {
                road?.Dispose();
                (roads as IDisposable)?.Dispose();
            }
        }
        // Nobody over there has heard anything of what follows.
        private void Lose()
        {
            if (sender.Reset()) Answer(NoteResult.Lost);
            KeepsNotes = air = false;
            Volatile.Write(ref progress, 0);
        }
        private static SongLinkState After(RoadFault fault) => fault switch
        {
            RoadFault.Refused => SongLinkState.Refused, RoadFault.Busy => SongLinkState.Unsteady, RoadFault.Old => SongLinkState.Old,
            RoadFault.Full => SongLinkState.Full, _ => SongLinkState.Searching
        };

        /// <summary>Says goodbye if there is time for it.</summary>
        public void Dispose()
        {
            leaving = true;
            poke.Set();
            // The device may hold a message for long. The thread then ends with the program.
            if (worker != Thread.CurrentThread && worker.Join(400)) poke.Dispose();
        }
    }
}
