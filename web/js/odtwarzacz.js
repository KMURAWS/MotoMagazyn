// odtwarzacz.js - odtwarzacz filmu z własnym interfejsem (W5).
//  * brak domyślnych kontrolek przeglądarki - przyciski, pasek postępu, prędkość, pełny ekran,
//  * napisy WebVTT (media/napisy-pl.vtt) wyświetlane we własnej warstwie z animacją pojawiania się,
//  * rozdziały WebVTT (media/rozdzialy-pl.vtt) - lista rozdziałów i zdarzenie zmiany rozdziału,
//    które synchronizuje animację infografiki VIN na stronie z czasem odtwarzania,
//  * skróty klawiszowe: Spacja/K - odtwarzaj/pauza, ←/→ - przewiń o 5 s, C - napisy, F - pełny ekran.

import { $, h } from './ui.js';

const fmtTime = s => {
    s = Math.max(0, Math.floor(s || 0));
    return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
};

export class VideoPlayer {
    constructor(root, { onChapter, chapterList } = {}) {
        this.root = root;
        this.video = $('video', root);
        this.onChapter = onChapter;
        this.playBtn = $('.vp-play', root);
        this.progress = $('.vp-progress', root);
        this.time = $('.vp-time', root);
        this.ccBtn = $('.vp-cc', root);
        this.speed = $('.vp-speed', root);
        this.fsBtn = $('.vp-fullscreen', root);
        this.captionBox = $('.vp-caption', root);
        this.chapterList = chapterList || $('.vp-chapters', root);
        this.captionsOn = true;
        this.chapters = [];

        const [captions, chapters] = [...this.video.textTracks];
        this.captions = captions;
        this.chapterTrack = chapters;
        // Ścieżki w trybie "hidden": przeglądarka je wczytuje i zgłasza zdarzenia, ale nie rysuje
        captions.mode = 'hidden';
        chapters.mode = 'hidden';
        captions.addEventListener('cuechange', () => this.renderCaption());
        chapters.addEventListener('cuechange', () => this.chapterChanged());
        const chapterEl = this.video.querySelector('track[kind="chapters"]');
        chapterEl.addEventListener('load', () => this.buildChapters());
        if (chapters.cues && chapters.cues.length) this.buildChapters();

        this.playBtn.addEventListener('click', () => this.toggle());
        this.video.addEventListener('click', () => this.toggle());
        this.video.addEventListener('play', () => this.updateState());
        this.video.addEventListener('pause', () => this.updateState());
        this.video.addEventListener('ended', () => this.updateState());
        this.video.addEventListener('loadedmetadata', () => this.updateTime());
        this.video.addEventListener('timeupdate', () => this.updateTime());
        this.progress.addEventListener('input', () => {
            this.video.currentTime = (Number(this.progress.value) / 1000) * (this.video.duration || 0);
        });
        this.ccBtn.addEventListener('click', () => this.toggleCaptions());
        this.speed.addEventListener('change', () => { this.video.playbackRate = Number(this.speed.value); });
        this.fsBtn.addEventListener('click', () => this.toggleFullscreen());
        root.addEventListener('keydown', e => this.onKey(e));
        this.updateState();
    }

    toggle() {
        if (this.video.paused || this.video.ended) this.video.play().catch(() => {});
        else this.video.pause();
    }

    pause() { if (!this.video.paused) this.video.pause(); }

    updateState() {
        const playing = !this.video.paused && !this.video.ended;
        this.playBtn.setAttribute('aria-label', playing ? 'Wstrzymaj film' : 'Odtwórz film');
        this.playBtn.classList.toggle('is-playing', playing);
        this.root.classList.toggle('playing', playing);
    }

    updateTime() {
        const d = this.video.duration || 0;
        const t = this.video.currentTime;
        this.progress.value = d ? Math.round((t / d) * 1000) : 0;
        this.progress.setAttribute('aria-valuetext', `${fmtTime(t)} z ${fmtTime(d)}`);
        this.progress.style.setProperty('--pos', `${d ? (t / d) * 100 : 0}%`);
        this.time.textContent = `${fmtTime(t)} / ${fmtTime(d)}`;
    }

    renderCaption() {
        const cue = this.captions.activeCues && this.captions.activeCues[0];
        if (!cue || !this.captionsOn) { this.captionBox.replaceChildren(); return; }
        // Każdy nowy napis to nowy element - animacja @keyframes uruchamia się ponownie
        const lines = cue.text.split('\n');
        this.captionBox.replaceChildren(h('span', { class: 'vp-caption-text' }, lines.map((l, i) => [i ? h('br') : null, l])));
    }

    toggleCaptions() {
        this.captionsOn = !this.captionsOn;
        this.ccBtn.setAttribute('aria-pressed', String(this.captionsOn));
        this.renderCaption();
    }

    toggleFullscreen() {
        if (document.fullscreenElement) document.exitFullscreen();
        else if (this.root.requestFullscreen) this.root.requestFullscreen().catch(() => {});
    }

    buildChapters() {
        const cues = this.chapterTrack.cues;
        if (!cues || !cues.length || this.chapters.length) return;
        this.chapters = [...cues];
        this.chapterList.replaceChildren(...this.chapters.map(cue => h('li', {},
            h('button', { type: 'button', class: 'vp-chapter', 'data-id': cue.id, onclick: () => { this.video.currentTime = cue.startTime + 0.01; this.video.play().catch(() => {}); } },
                h('span', { class: 'vp-chapter-time' }, fmtTime(cue.startTime)), cue.text))));
    }

    chapterChanged() {
        const cue = this.chapterTrack.activeCues && this.chapterTrack.activeCues[0];
        const id = cue ? cue.id : null;
        this.chapterList.querySelectorAll('.vp-chapter').forEach(b => {
            const active = b.dataset.id === id;
            b.classList.toggle('active', active);
            if (active) b.setAttribute('aria-current', 'true'); else b.removeAttribute('aria-current');
        });
        if (this.onChapter) this.onChapter(id);
    }

    onKey(e) {
        if (e.target.closest('select') || e.target.closest('input')) return;
        const k = e.key.toLowerCase();
        if ((k === ' ' || k === 'enter') && e.target.closest('button')) return;  // przycisk obsłuży to sam
        if (k === ' ' || k === 'k') { e.preventDefault(); this.toggle(); }
        else if (k === 'arrowright') { e.preventDefault(); this.video.currentTime = Math.min(this.video.duration || 0, this.video.currentTime + 5); }
        else if (k === 'arrowleft') { e.preventDefault(); this.video.currentTime = Math.max(0, this.video.currentTime - 5); }
        else if (k === 'c') this.toggleCaptions();
        else if (k === 'f') this.toggleFullscreen();
    }
}
