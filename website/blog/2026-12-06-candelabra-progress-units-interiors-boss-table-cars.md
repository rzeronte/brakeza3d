---
slug: candelabra-progress-units-interiors-boss-table-cars
title: "Candelabra progress report: new units, interiors, the Boss's Table and new cars"
description: "What changed in Candelabra, the city-scale RTS built with Brakeza3D: six re-modelled units with faction skins, a set of explorable interiors, the new territory map (the Boss's Table) and twelve new traffic cars."
image: /img/candelabra/06-12-26/MesaDelJefeRadar.png
authors: [eduardo]
tags: [brakeza3d, candelabra, rts, gamedev]
---

Candelabra keeps moving, and this time there is no brand-new system to announce. This post is about
the opposite: **things that already existed and got a lot better**. The units, the interiors, the
territory map and the traffic were all in the game before. Now they look and play like they should.

<!-- truncate -->

![The city at night with the crane in the central plaza](/img/candelabra/06-12-26/CapturaCochesnuevos.png)

## Units: a new look, one skin per gang

The six units you command (agitator, brawler, sniper, medic, worker and soldier) have been
re-modelled. The new versions are baked into a single texture per unit, which keeps them light on the
GPU: that matters when a battle puts a few hundred of them on screen.

The bigger change is how factions are told apart. Every unit has a **colour variant per faction**:
yellow for the Kings (you), red for the Demons, green for the Flies and purple for the Vipers. The
screenshot below is the Blender scene I use to check them side by side. It is a pure colour check,
and it is the quickest way to catch a unit that reads as the wrong gang from the top-down camera.

![All units in every faction colour, in Blender](/img/candelabra/06-12-26/CapturaBlenderPersonajes.png)

The character portraits that show up in dialogues and in the HUD went through a pass as well.

![Character avatars](/img/candelabra/06-12-26/RetratosAvatares.png)

## Interiors: more places to walk into

The city is not only streets any more. A good part of the story happens **inside buildings**, and the
set of interiors you can enter has grown: the police station, the hospital, the church, the school,
the mechanic's garage, the sewers, the metro stations and the arena.

Each one is modelled in Blender, exported with the same pipeline as the rest of the game, and it
comes with its own pathfinding map, ambient sound and clickable objects that hold clues. A few
background civilians stand around inside, so the places do not feel empty.

![Police station interior](/img/candelabra/06-12-26/InteriorComisaria.png)

![Hospital interior](/img/candelabra/06-12-26/InteriorHospital.png)

![Church interior](/img/candelabra/06-12-26/InteriorIglesia.png)

![School interior](/img/candelabra/06-12-26/InteriorColegioSanil.png)

![Garage interior](/img/candelabra/06-12-26/InteriorGarage.png)

![Sewers](/img/candelabra/06-12-26/InteriorAlcantarilla.png)

![Another corner of the sewers](/img/candelabra/06-12-26/InteriorAlcantarilla02.png)

![Metro station](/img/candelabra/06-12-26/InteriorMetro.png)

![Metro station, platform](/img/candelabra/06-12-26/IntetriorMetro02.png)

![Metro station, entrance](/img/candelabra/06-12-26/IntroMetro03.png)

![The arena](/img/candelabra/06-12-26/InteriorArena.png)

Some of these interiors still use flat-colour placeholders for the clickable props. They are playable,
and the art pass on the small objects comes next.

## The Boss's Table: the territory map

The `M` screen used to be a "buy buildings" mode. It is now **The Boss's Table**: a full map of the
city with a selector of **view modes** in the top right corner. The classic buildings view is still
there, but the map can now answer different questions.

**Territory** shows who owns what. The left panel counts districts per faction, and the map is
painted with each gang's colour.

![Boss's Table, territory mode](/img/candelabra/06-12-26/MesaDelJefeConquistas.png)

**Heat** is the mode I like the most. It overlays the violence on the map and lets you filter it:
all of it, only the violence you cause, gang wars, or police pressure. It makes it obvious why a
district suddenly has patrols in it.

![Boss's Table, heat mode](/img/candelabra/06-12-26/MesaDelJefeCalor.png)

**Radar** is a rotating sweep. Enemies and gangs appear only when the beam passes over them, and fade
out a couple of seconds later. It is a bit of theatre, but it makes scouting feel like a mission
instead of a menu.

![Boss's Table, radar mode](/img/candelabra/06-12-26/MesaDelJefeRadar.png)

Only a few of the planned modes are done. The rest are placeholders with a tooltip that explains what
they will do, and I will fill them in one by one.

## Graffiti and rooftops that show who owns the block

Ownership is also visible in the city itself. Buildings you take get **graffiti on the ground around
them in the colour of the faction**, and the rooftops are textured to match, so you can read the map
from the normal game camera without opening anything.

![Ground graffiti per faction](/img/candelabra/06-12-26/GraffitiSueloFactions.png)

![Textured rooftops per faction](/img/candelabra/06-12-26/AzoteaTexturizadaFaction.png)

![Another view of the ground graffiti](/img/candelabra/06-12-26/GrafficiSueloFaction.png)

## Cars: twelve new traffic models

Traffic used to repeat the same few vehicles, and they looked small next to the police cars. There
are now **twelve new traffic car models**, all exported to the same scale, with a per-model size
adjustment for the lowest ones. The police and gang cars are slightly smaller than before so the
three groups read well together in the street.

![The twelve new cars in Blender](/img/candelabra/06-12-26/CapturaBlenderCoches.png)

The motorbikes got the same treatment: four low-poly models, now with riders sitting on them.

![The new motorbikes in Blender](/img/candelabra/06-12-26/CapturaBlenderMotos.png)

## And a new square

The central square has a new look as well, and it is where the whole story starts.

![Plaza Pelayo](/img/candelabra/06-12-26/PlazaPelayo.png)

## What is next

- Art pass on the interior props, replacing the placeholder colours.
- More Boss's Table view modes.
- Playtesting all of this in long sessions, especially the heat mode and the new traffic density.

Everything here is built with the engine's own tools: Blender, the export scripts, Lua and the
Brakeza3D editor. If you want to follow the project, the previous posts have the long version of
[how the game came together](/blog/making-of-candelabra).
