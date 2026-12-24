# The tunes on the cylinders, written down here by hand from the melodies as everybody knows them; no edition,
# arrangement or recording was used. Everything is in the public domain, the last one was made for this player.
#   Wiegenlied op. 49 no. 4      Johannes Brahms, 1868            (died 1897)
#   Fuer Elise WoO 59            Ludwig van Beethoven, 1810       (died 1827)
#   Greensleeves                 English, registered 1580
#   Stille Nacht                 Franz Xaver Gruber, 1818         (died 1863)
#   Arirang                      Korean folk song
#   Canon in D (here in C)       Johann Pachelbel, about 1680     (died 1706)
#   Home, Sweet Home             Henry Bishop, 1823               (died 1855)
#   The Bottom Drawer            made for this player, 2026
# A voice is 'note/length' in steps, '.' a rest. The accompaniment is ours: a low tooth where the harmony changes,
# a high one where the melody rests, and never the tooth that the melody is about to use.
NOTES = ['G4', 'A4', 'B4', 'C5', 'D5', 'E5', 'F5', 'G5', 'G#5', 'A5', 'B5', 'C6', 'D6', 'D#6', 'E6', 'F6', 'F#6', 'G6']

def voice(steps, text, at=0, k=1):
    for tok in text.replace('|', ' ').split():
        n, _, d = tok.partition('/'); d = int(d or 1) * k
        for one in n.split('+'):
            if one != '.':
                one = one[0].upper() + one[1:]; assert one in NOTES, one; steps[at % len(steps)].add(one)
        at += d
    return at
def tune(title, by, steps, tempo, beat, bar, *voices):
    s = [set() for _ in range(steps)]
    for v in voices:
        at, text = v[:2]; end = voice(s, text, at); assert end - at <= steps, (title, end - at)
    rows = [' '.join(sorted(x, key=NOTES.index)) or '-' for x in s]
    return f'title: {title}\nby: {by}\ntempo: {tempo}\nbeat: {beat}\nbar: {bar}\n' + '\n'.join(rows) + '\n'

TUNES = [
    # 3/4 in eighths, sixteen bars; it begins with the third beat
    tune('자장가|Lullaby', '브람스, 1868|Brahms, 1868', 96, 150, 2, 3,
         (0, 'e5 e5 | g5/3 e5 e5/2 | g5/4 e5 g5 | c6/2 b5/3 a5 | a5/2 g5/2 d5 e5 | f5/2 d5/2 d5 e5 | f5/4 d5 f5 | b5 a5 g5/2 b5/2 | c6/4 c5 c5'),
         (50, 'c6/4 a5 f5 | g5/4 e5 c5 | f5/2 g5/2 a5/2 | g5/4 c5 c5 | c6/4 a5 f5 | g5/4 e5 c5 | f5/2 e5/2 d5/2 | c5/4'),
         (2, 'g4/4 e6/2 | c5/2 e6/2 ./2 | g4/4 e6/2 | c5/4 ./2 | b4/4 g6/2 | g4/2 b4/2 ./2 | d5/4 f6/2 | g4/2 e6/2 ./2'),
         (50, 'a4/2 f6/2 ./2 | c5/2 e6/2 ./2 | b4/4 f6/2 | g4/2 e6/2 ./2 | a4/2 f6/2 ./2 | g4/2 e6/2 ./2 | b4/4 b5/2 | g4 e5 g5 c6')),
    # 3/8 in sixteenths: the theme, the middle, the way back, the theme
    tune('엘리제를 위하여|Für Elise', '베토벤, 1810|Beethoven, 1810', 126, 270, 2, 3,
         (0, 'e6 d#6 | e6 d#6 e6 b5 d6 c6 | a5/3 c5 e5 a5 | b5/3 e5 g#5 b5 | c6/3 e5 e6 d#6 | e6 d#6 e6 b5 d6 c6 | a5/3 c5 e5 a5 | b5/3 e5 c6 b5 | a5/3 b5 c6 d6'),
         (50, 'e6/3 g5 f6 e6 | d6/3 f5 e6 d6 | c6/3 e5 d6 c6 | b5/2 e5 e6/2 e5 | e6/2 d#6 e6/2 d#6'),
         (80, 'e6 d#6 e6 b5 d6 c6 | a5/3 c5 e5 a5 | b5/3 e5 g#5 b5 | c6/3 e5 e6 d#6 | e6 d#6 e6 b5 d6 c6 | a5/3 c5 e5 a5 | b5/3 e5 c6 b5 | a5/4'),
         (8, 'a4 e5 ./4 | b4 ./5 | a4 c5 ./4 | ./6 | a4 e5 ./4 | b4 ./5 | a4 e5 ./4 | c5 e5 ./4 | g4 b4 ./4 | a4 c5 ./4 | b4 ./5'),
         (86, 'a4 e5 ./4 | b4 ./5 | a4 c5 ./4 | ./6 | a4 e5 ./4 | b4 ./5 | a4 e5 ./2')),
    # 6/8 in eighths, the verse and the refrain
    tune('푸른 옷소매|Greensleeves', '영국 옛 노래, 1580|English song, 1580', 96, 210, 3, 2,
         (0, 'a5 | c6/2 d6 | e6 f#6 e6 | d6/2 b5 | g5 a5 b5 | c6/2 a5 | a5 g#5 a5 | b5/2 g#5 | e5/2 a5'),
         (25, 'c6/2 d6 | e6 f#6 e6 | d6/2 b5 | g5 a5 b5 | c6 b5 a5 | g#5 e5 g#5 | a5/3 | a5/3'),
         (49, 'g6/3 | g6 f#6 e6 | d6/2 b5 | g5 a5 b5 | c6/2 a5 | a5 g#5 a5 | b5/2 g#5 | e5/3'),
         (73, 'g6/3 | g6 f#6 e6 | d6/2 b5 | g5 a5 b5 | c6 b5 a5 | g#5 e5 g#5 | a5/3 | a5/2'),
         (1, 'a4 e5/2 | c5/3 | g4 d5/2 | b4/3 | a4 e5/2 | f5/3 | b4 e5/2 | b4/3'),
         (25, 'a4 e5/2 | c5/3 | g4 d5/2 | b4/3 | a4/3 | b4/3 | a4 c5 e5 | a4/3'),
         (49, 'c5 e5 g5 | c5/3 | g4 d5/2 | b4/3 | a4 e5/2 | f5/3 | b4 e5/2 | b4 g#5 b5'),
         (73, 'c5 e5 g5 | c5/3 | g4 d5/2 | b4/3 | a4/3 | b4/3 | a4 c5 e5 | a4/2')),
    # 6/8 in sixteenths, all twelve bars
    tune('고요한 밤|Silent Night', '그루버, 1818|Gruber, 1818', 144, 290, 6, 2,
         (0, 'g5/3 a5 g5/2 e5/6 | g5/3 a5 g5/2 e5/6 | d6/4 d6/2 b5/6 | c6/4 c6/2 g5/6 | a5/4 a5/2 c6/3 b5 a5/2 | g5/3 a5 g5/2 e5/6'),
         (72, 'a5/4 a5/2 c6/3 b5 a5/2 | g5/3 a5 g5/2 e5/6 | d6/4 d6/2 f6/3 d6 b5/2 | c6/6 e6/6 | c6/2 g5/2 e5/2 g5/3 f5 d5/2 | c5/12'),
         (0, 'c5/6 g4/2 c6/2 e6/2 | c5/6 g4/2 c6/2 e6/2 | g4/6 b4/2 d5/2 f5/2 | c5/6 g4/2 e6/2 ./2 | a4/6 f5/6 | c5/6 g4/2 c6/2 e6/2'),
         (72, 'a4/6 f5/6 | c5/6 g4/2 c6/2 e6/2 | g4/6 b4/6 | c5/6 g4/2 g5/2 g6/2 | g4/6 b4/6 | g4/2 e5/2 g5/2 c6/2 e6/2 g6/2')),
    # 3/4 in eighths
    tune('아리랑|Arirang', '한국 민요|Korean folk song', 96, 180, 2, 3,
         (0, 'g5/3 a5 g5 a5 | c6/3 d6 c6 d6 | e6/2 d6 e6 c6 a5 | g5/3 a5 g5 a5 | c6/3 d6 c6 d6 | e6 d6 c6 a5 g5 a5 | c6/3 d6 c6/2 | c6/6'),
         (48, 'g6/4 g6/2 | g6/2 e6/2 d6/2 | e6/2 d6 e6 c6 a5 | g5/3 a5 g5 a5 | c6/3 d6 c6 d6 | e6 d6 c6 a5 g5 a5 | c6/3 d6 c6/2 | c6/6'),
         (0, 'c5/2 e5/2 ./2 | g4/2 e5/2 ./2 | a4/4 ./2 | c5/2 e5/2 ./2 | g4/2 e5/2 ./2 | c5/4 ./2 | g4/2 e5/2 ./2 | c5/2 g5/2 e5/2'),
         (48, 'c5/2 e5/2 c6/2 | c5/2 g4/2 ./2 | a4/4 ./2 | c5/2 e5/2 ./2 | g4/2 e5/2 ./2 | c5/4 ./2 | g4/2 e5/2 ./2 | c5/2 g5/2 e6/2')),
    # 4/4, four times the ground of eight notes, in sixteenths
    tune('캐논|Canon', '파헬벨, 1680년쯤|Pachelbel, about 1680', 128, 270, 4, 4,
         (0, 'e6/4 d6/4 c6/4 b5/4 | a5/4 g5/4 a5/4 b5/4'),
         (32, 'c6/2 e6/2 g6/2 f6/2 e6/2 c6/2 e6/2 d6/2 | c6/2 a5/2 c6/2 g6/2 f6/2 a5/2 g6/2 f6/2'),
         (64, 'g6/2 e6 f6 g6/2 e6 f6 g6 g5 a5 b5 c6 d6 e6 f6 | e6/2 c6 d6 e6/2 e5 f5 g5 a5 g5 f5 g5 e5 f5 g5'),
         (96, 'f5/2 a5 g5 f5/2 e5 d5 e5 d5 c5 d5 e5 f5 g5 a5 | f5/2 a5 g5 a5/2 b5 c6 g5 a5 b5 c6 d6 e6 f6 g6'),
         (0, 'c5/4 g4/4 a4/4 e5/4 | f5/4 c5/4 f5/4 g4/4'), (2, 'g5/4 g5/4 e5/4 g5/4 | c5/4 e5/4 c5/4 d5/4'),
         (32, 'c5/4 g4/4 a4/4 e5/4 | f5/4 c5/4 f5/4 g4/4'), (64, 'c5/4 g4/4 a4/4 e5/4 | f5/4 c5/4 a4/4 g4/4'), (96, 'a4/4 c5/4 a4/4 g4/4 | a4/4 c5/4 f5/4 g4/4')),
    # 4/4 in eighths, both halves
    tune('즐거운 나의 집|Home, Sweet Home', '비숍, 1823|Bishop, 1823', 128, 190, 2, 4,
         (0, 'c5 d5 | e5/3 f5 f5/3 g5 | g5/4 e5/3 g5 | f5/3 e5 f5/3 d5 | e5/6 c5 d5 | e5/3 f5 f5/3 g5 | g5/4 e5/3 g5 | f5/3 e5 f5/3 d5 | c5/7'),
         (65, 'g5 | c6/3 b5 a5/3 g5 | g5/4 e5/3 g5 | f5/3 e5 f5/3 d5 | e5/7 g5 | c6/3 b5 a5/3 g5 | g5/4 e5/3 g5 | f5/3 e5 f5/3 d5 | c5/6'),
         (2, 'g4/2 c6/2 a4/2 c6/2 | c5/2 c6/2 g4/2 c6/2 | b4/2 b5/2 g4/2 b5/2 | c5/2 g5/2 c6/2 ./2 | g4/2 c6/2 a4/2 c6/2 | c5/2 c6/2 g4/2 c6/2 | b4/2 b5/2 g4/2 b5/2 | g4/2 e5/2 c6/2 e6/2'),
         (66, 'c5/2 e6/2 a4/2 f6/2 | c5/2 e6/2 g4/2 c6/2 | b4/2 b5/2 g4/2 b5/2 | c5/2 c6/2 e6/2 ./2 | c5/2 e6/2 a4/2 f6/2 | c5/2 e6/2 g4/2 c6/2 | b4/2 b5/2 g4/2 b5/2 | g4 e5 g5 c6 e6/2')),
    # 3/4 in eighths, a small waltz
    tune('맨 아래 서랍|The Bottom Drawer', '서랍에서, 2026|from this drawer, 2026', 96, 200, 2, 3,
         (0, 'e6/2 c6/2 a5/2 | c6/2 a5/2 f5/2 | g5/2 c6/2 e6/2 | d6/4 b5/2 | e6/2 f6 e6 c6/2 | a5/2 d6 c6 a5/2 | b5/2 a5 b5 d6/2 | c6/4 g5/2'),
         (48, 'a5/2 c6/2 e6/2 | g6/2 f6 e6 d6/2 | f6/2 e6/2 c6/2 | e6/4 g5/2 | a5/2 d6/2 f6/2 | e6 d6 b5/2 g5/2 | c6/2 b5 c6 g5 e5 | c6/6'),
         (0, 'a4/2 e5/4 | f5/2 c5/4 | c5/2 g4/4 | g4/2 d5/4 | a4/2 e5/4 | f5/2 c5/4 | g4/2 d5/4 | c5/2 e5/4'),
         (48, 'a4/2 e5/4 | b4/2 g5/4 | a4/2 f5/4 | c5/2 g4 c5/3 | d5/2 a4/4 | g4/2 d5/4 | a4/2 e5/4 | c5/2 g5 e6 g6/2')),
]
if __name__ == '__main__':
    for t in TUNES:
        rows = t.split('\n')[5:-1]; print(t.split('\n')[0], len(rows), 'steps', sum(len(r.split()) for r in rows if r != '-'), 'pins', 60 * len(rows) / int(t.split('\n')[2][7:]), 's')
