// Videos de YouTube del sitio. Cada uno tiene su propia página de visualización (/videos/<slug>):
// Google solo indexa un vídeo si la página está dedicada a él (el vídeo es el contenido principal).
// Los datos (título, duración, fecha de subida) son los de YouTube; al añadir un vídeo nuevo, crear
// también src/pages/videos/<slug>.js que use <VideoWatchPage video={...} />.
export const videos = [
    {
        id: 'eS_CgKecofA',
        slug: 'candelabra-gameplay-preview',
        name: 'Candelabra: Story of a Dead Man, Gameplay Preview',
        shortName: 'Candelabra — Gameplay Preview',
        description:
            'Gameplay preview of Candelabra: Story of a Dead Man, a gritty real-time strategy game set in a ghetto ruled by gangs, ' +
            'built with the open-source Brakeza3D engine. Gang and police battles, taking over buildings, driving through the city, ' +
            'the Boss Table and the arena fights, all recorded in-engine.',
        duration: 'PT2M46S',
        durationLabel: '2:46',
        uploadDate: '2026-12-13T07:16:04-08:00',
        topics: ['Candelabra', 'real-time strategy', 'gameplay', 'Brakeza3D game made with the engine'],
    },
    {
        id: 'LalaVkiNkdw',
        thumbnailQuality: 'sddefault',
        slug: 'candelabra-in-game-trailer',
        name: 'Candelabra — In-Game Trailer | Real-time strategy built on a custom 3D engine',
        shortName: 'Candelabra — In-Game Trailer',
        description:
            'In-game trailer of Candelabra, a real-time strategy game set in a gang-ruled city with a day and night cycle, ' +
            'explorable interiors, quests and a hero who fights alongside your units. Real gameplay captured in-engine, ' +
            'built with Brakeza3D.',
        duration: 'PT4M12S',
        durationLabel: '4:12',
        uploadDate: '2026-11-23T15:30:56-08:00',
        topics: ['Candelabra', 'real-time strategy', 'trailer', 'Brakeza3D game made with the engine'],
    },
    {
        id: '_719nP1fJsY',
        slug: 'candelabra-preview',
        name: 'CANDELABRA — Preview | A Crime-City RTS made with Brakeza3D',
        shortName: 'CANDELABRA — Preview',
        description:
            'Preview of Candelabra, a crime-city real-time strategy game made with the open-source Brakeza3D engine. ' +
            'The Professor has been hung from a crane, in plain sight of the whole city.',
        duration: 'PT3M22S',
        durationLabel: '3:22',
        uploadDate: '2026-11-10T15:24:13-08:00',
        topics: ['Candelabra', 'real-time strategy', 'crime city', 'Brakeza3D game made with the engine'],
    },
    {
        id: 'VtCWW-WrppE',
        slug: 'engine-demo-tour',
        name: 'Brakeza3D v0.26.10 - Open Source 3D Game Engine: Full demo tour',
        shortName: 'Brakeza3D v0.26.10 — Full demo tour',
        description:
            'Brakeza3D is an open-source 3D/2D game engine written in C++ with OpenGL deferred rendering, an ImGui editor, ' +
            'Bullet physics and Lua scripting. This is a full tour of the engine demos.',
        duration: 'PT19M41S',
        durationLabel: '19:41',
        uploadDate: '2026-10-22T14:45:46-07:00',
        topics: ['open source game engine', 'C++', 'OpenGL', 'Bullet physics', 'Lua scripting', 'editor'],
    },
    {
        id: 'jVw86U4L6mo',
        slug: 'darkheaz-trailer',
        name: 'Project DarkHeaZ | Remake built 100% in Lua with Brakeza3D 0.26.10',
        shortName: 'Project DarkHeaZ — Trailer',
        description:
            'Project DarkHeaZ is a fast arcade space shooter rebuilt 100% in Lua on top of the open-source Brakeza3D engine. ' +
            'Almost four minutes of gameplay across eleven levels, from level 13 to level 48.',
        duration: 'PT4M17S',
        durationLabel: '4:17',
        uploadDate: '2026-11-25T08:00:45-08:00',
        topics: ['Project DarkHeaZ', 'arcade space shooter', 'Lua scripting', 'Brakeza3D game made with the engine'],
    },
];

export const SITE_URL = 'https://brakeza.com';

export const videoUrl = (v) => `${SITE_URL}/videos/${v.slug}`;
export const embedUrl = (v) => `https://www.youtube.com/embed/${v.id}`;
export const watchOnYoutubeUrl = (v) => `https://www.youtube.com/watch?v=${v.id}`;
// YouTube no genera maxresdefault para todos los vídeos (p. ej. si se subió a menos de 1080p): ese vídeo
// declara thumbnailQuality: 'sddefault' (o 'hqdefault').
export const thumbnailUrl = (v) => `https://i.ytimg.com/vi/${v.id}/${v.thumbnailQuality || 'maxresdefault'}.jpg`;
