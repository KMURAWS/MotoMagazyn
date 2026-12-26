#!/usr/bin/env python3
"""
generuj_film.py - tworzy film-poradnik "Gdzie znaleźć numer VIN?" (materiał własny).

Zasada działania:
  * film ma 48 sekund po 25 klatek, czyli 1200 obrazków 1280x720,
  * każdą klatkę rysuje funkcja klatka(t), gdzie t to czas w sekundach,
  * gotowe klatki są przekazywane do programu ffmpeg, który skleja je w plik MP4.

Sceny (te same czasy są w plikach napisy-pl.vtt i rozdzialy-pl.vtt):
   0-6 s   tytuł
   6-21 s  gdzie szukać numeru VIN
  21-36 s  budowa numeru VIN (WMI, VDS, VIS)
  36-48 s  wyszukiwanie w aplikacji

Wymagania: Python 3, biblioteka Pillow (pip install pillow), program ffmpeg.
Użycie:    python tools/generuj_film.py
"""
import os
import subprocess

from PIL import Image, ImageDraw, ImageFont

SZEROKOSC, WYSOKOSC, FPS, CZAS = 1280, 720, 25, 48
KATALOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "web", "media")
VIN = "WVWZZZAUZFW123456"

# kolory
TLO = (28, 33, 43)
PANEL = (45, 52, 66)
BIALY = (255, 255, 255)
SZARY = (180, 188, 200)
POMARANCZ = (247, 103, 7)
NIEBIESKI = (116, 180, 255)
ZIELONY = (110, 210, 130)


def czcionka(rozmiar, pogrubiona=False):
    """Szuka czcionki DejaVu (Linux) lub Arial (Windows)."""
    nazwy = ["DejaVuSans-Bold.ttf", "arialbd.ttf"] if pogrubiona else ["DejaVuSans.ttf", "arial.ttf"]
    for katalog in ["/usr/share/fonts/truetype/dejavu/", "C:/Windows/Fonts/"]:
        for nazwa in nazwy:
            try:
                return ImageFont.truetype(katalog + nazwa, rozmiar)
            except OSError:
                pass
    return ImageFont.load_default()


TYTUL = czcionka(56, True)
NAGLOWEK = czcionka(36, True)
TEKST = czcionka(28)
MALY = czcionka(22)
VIN_FONT = czcionka(60, True)
VIN_MALY = czcionka(44, True)


def scena_tytul(d, t):
    d.rounded_rectangle([590, 160, 690, 260], 20, fill=POMARANCZ)
    d.ellipse([615, 185, 665, 235], outline=BIALY, width=8)
    d.text((640, 360), "Gdzie znaleźć numer VIN?", font=TYTUL, fill=BIALY, anchor="mm")
    if t > 1.5:
        d.text((640, 430), "Poradnik MotoMagazyn – dobór części po numerze nadwozia", font=TEKST, fill=SZARY, anchor="mm")


def scena_gdzie(d, t):
    d.text((60, 60), "Gdzie szukać numeru VIN", font=NAGLOWEK, fill=BIALY, anchor="lm")
    # samochód z prostych kształtów
    d.rounded_rectangle([60, 300, 620, 390], 20, fill=(92, 104, 124))
    d.polygon([(180, 300), (240, 230), (440, 230), (520, 300)], fill=(92, 104, 124))
    d.polygon([(200, 296), (248, 240), (430, 240), (500, 296)], fill=(150, 190, 230))
    for x in (170, 510):
        d.ellipse([x - 45, 345, x + 45, 435], fill=(20, 22, 28))
    miejsca = [
        (8, (470, 270), "Dolny róg przedniej szyby"),
        (11, (360, 330), "Tabliczka na słupku drzwi kierowcy"),
        (14, (575, 320), "Komora silnika (przegroda czołowa)"),
        (17, None, "Dowód rejestracyjny – pole E"),
    ]
    for nr, (start, punkt, opis) in enumerate(miejsca, start=1):
        if t < start:
            continue
        if punkt:  # numerowany znacznik na samochodzie
            x, y = punkt
            d.ellipse([x - 22, y - 22, x + 22, y + 22], fill=POMARANCZ)
            d.text((x, y), str(nr), font=MALY, fill=BIALY, anchor="mm")
        y = 170 + (nr - 1) * 95  # opis na liście po prawej
        d.rounded_rectangle([680, y, 1220, y + 75], 14, fill=PANEL)
        d.text((710, y + 37), f"{nr}. {opis}", font=MALY, fill=BIALY, anchor="lm")


def scena_budowa(d, t):
    d.text((60, 60), "Budowa numeru VIN (17 znaków)", font=NAGLOWEK, fill=BIALY, anchor="lm")
    wpisane = min(17, int((t - 21) * 6))  # efekt pisania: 6 znaków na sekundę
    sekcje = [  # (od, do, kolor, sekunda pojawienia się, opis)
        (0, 3, POMARANCZ, 24.5, "WMI (1–3) – producent: Volkswagen, Niemcy"),
        (3, 9, NIEBIESKI, 27.5, "VDS (4–9) – opis pojazdu: model, nadwozie, silnik"),
        (9, 17, ZIELONY, 31.0, "VIS (10–17) – rok modelowy F = 2015, fabryka, numer seryjny"),
    ]
    x0, szer = 147, 58
    for i in range(wpisane):
        kolor = BIALY
        for od, do, k, start, _ in sekcje:
            if od <= i < do and t >= start:
                kolor = k
        d.text((x0 + i * szer + szer // 2, 260), VIN[i], font=VIN_FONT, fill=kolor, anchor="mm")
    for nr, (od, do, kolor, start, opis) in enumerate(sekcje):
        if t >= start:
            d.rectangle([x0 + od * szer + 3, 215, x0 + do * szer - 3, 305], outline=kolor, width=4)
            y = 390 + nr * 85
            d.rounded_rectangle([160, y, 1120, y + 66], 14, fill=PANEL)
            d.text((190, y + 33), opis, font=TEKST, fill=kolor, anchor="lm")


def scena_aplikacja(d, t):
    d.text((60, 60), "Wyszukiwanie części w MotoMagazynie", font=NAGLOWEK, fill=BIALY, anchor="lm")
    d.rounded_rectangle([60, 120, 1220, 210], 14, fill=BIALY)
    d.text((90, 165), VIN, font=VIN_MALY, fill=(30, 30, 30), anchor="lm")
    d.rounded_rectangle([960, 135, 1200, 195], 10, fill=(194, 65, 12))
    d.text((1080, 165), "Wyszukaj części", font=MALY, fill=BIALY, anchor="mm")
    if t >= 39:
        d.rounded_rectangle([60, 240, 1220, 330], 14, fill=(40, 80, 55))
        d.text((90, 285), "Volkswagen Golf VII 1.6 TDI • rok 2015 • dopasowano po VIN", font=TEKST, fill=BIALY, anchor="lm")
    czesci = [("HU 6008/1 z  Filtr oleju", "14 szt."), ("GDB1550  Klocki hamulcowe", "7 szt."),
              ("AP 139/2  Filtr powietrza", "2 szt."), ("F 026 407 157  Filtr oleju", "brak → zamiennik")]
    for i, (nazwa, stan) in enumerate(czesci):
        if t >= 40 + i * 0.6:  # kolejne wiersze pojawiają się co 0,6 s
            y = 360 + i * 70
            d.rounded_rectangle([60, y, 1220, y + 58], 10, fill=PANEL)
            d.text((90, y + 29), nazwa, font=MALY, fill=BIALY, anchor="lm")
            d.text((1190, y + 29), stan, font=MALY, fill=ZIELONY if "szt" in stan else POMARANCZ, anchor="rm")
    if t >= 44.5:
        d.rectangle([0, 650, SZEROKOSC, WYSOKOSC], fill=POMARANCZ)
        d.text((640, 685), "Szybko i bez pomyłek – dobór części po numerze VIN", font=TEKST, fill=BIALY, anchor="mm")


def klatka(t):
    """Rysuje jedną klatkę filmu dla czasu t (w sekundach)."""
    obraz = Image.new("RGB", (SZEROKOSC, WYSOKOSC), TLO)
    d = ImageDraw.Draw(obraz)
    if t < 6:
        scena_tytul(d, t)
    elif t < 21:
        scena_gdzie(d, t)
    elif t < 36:
        scena_budowa(d, t)
    else:
        scena_aplikacja(d, t)
    d.rectangle([0, WYSOKOSC - 4, int(SZEROKOSC * t / CZAS), WYSOKOSC], fill=POMARANCZ)  # pasek postępu
    return obraz


def main():
    os.makedirs(os.path.join(KATALOG, "img"), exist_ok=True)
    plik = os.path.join(KATALOG, "film-vin.mp4")
    # ffmpeg odbiera surowe klatki (rgb24) przez standardowe wejście i koduje je do H.264
    ffmpeg = subprocess.Popen(
        ["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
         "-s", f"{SZEROKOSC}x{WYSOKOSC}", "-r", str(FPS), "-i", "-",
         "-c:v", "libx264", "-preset", "veryfast", "-crf", "27", "-pix_fmt", "yuv420p",
         "-movflags", "+faststart", plik],
        stdin=subprocess.PIPE)
    for numer in range(CZAS * FPS):
        ffmpeg.stdin.write(klatka(numer / FPS).tobytes())
    ffmpeg.stdin.close()
    ffmpeg.wait()
    klatka(33).save(os.path.join(KATALOG, "img", "film-poster.webp"), quality=80)  # obraz podglądu
    print("Zapisano", plik)


if __name__ == "__main__":
    main()
