---
slug: surviving-the-age-of-ai-slop
title: "Surviving the Age of AI Slop: how I try to keep Candelabra from becoming generic"
description: "A solo developer's notes on using AI agents without shipping slop: start from decisions, cut scope, keep the drafts, and review everything. With the ugly early screenshots of Candelabra, including the bigger map I threw away."
image: /img/candelabra/early/first-map-blender.jpg
authors: [eduardo]
tags: [brakeza3d, candelabra, ai, gamedev, community]
---

Every week there is more of it: generic art, generic text, generic games. Plausible on the surface, produced in seconds, and reviewed by nobody. The name that stuck for it is **AI slop**, and as someone who builds a game with AI agents every day, I think about it a lot.

I use AI agents a lot. I wrote about that in [What You Can Build with Brakeza3D, and Using It with AI Agents](/blog/ai-friendly-game-engine), and [Candelabra](/blog/making-of-candelabra) is built with them every day. So this is not an anti-AI post. It is a set of notes on how I try to keep the result from turning into slop, illustrated with something I rarely show: the ugly early screenshots.

<!-- truncate -->

## Slop is output that nobody decided

For me the problem is not that a machine produced something. The problem is that **nobody made a decision about it**. A prompt goes in, a plausible thing comes out, and it ships because it was cheap to produce. The author never asked whether it was the right thing, only whether it was acceptable.

That gives a practical test. For anything in the game, I should be able to answer *why is it like this?* with a reason that is mine. If the honest answer is "because the model gave me that", it is slop, even if it looks fine.

## Start from a decision, not from a prompt

Candelabra did not start with the map you see today. In April I started from a much bigger and harder one: an irregular city split in two by a river, with hills, bridges, ring roads and districts of every shape. It looked great in Blender.

![The first map, a river-split city built in Blender](/img/candelabra/early/first-map-blender.jpg)

I even took it into the engine, with its walkable grid and a first HUD of resources and units.

![The first map inside the engine, with its walkable grid](/img/candelabra/early/first-map-grid.jpg)

Then reality arrived. A map like that is not one problem, it is a multiplier on every other system: pathfinding grids, fog of war, traffic, civilians, the minimap, where buildings can be bought, how districts are balanced. I realised that the map was **too complex for the game I could actually finish**, so I made a decision that no tool would have made for me: I threw it away and simplified.

The current map is a clean, almost square city with a few big plazas, radial avenues and clearly separated districts. It is less impressive as a picture and much better as a game.

![The simplified map layout, with districts marked by colour](/img/candelabra/early/simplified-map-layout.png)

An AI agent can build almost any map you describe. Deciding that *this* map is the wrong one is the part that stays yours.

## Keep the drafts

One thing I notice about slop is that it has no history. It appears finished, with no earlier versions, no dead ends and no things that were tried and dropped. Real work leaves a trail, and it is usually ugly.

This is what the very first prototype looked like: a flat grid with debug text for the HUD, almost nothing to see.

![The first prototype: a grid, debug text and a minimap](/img/candelabra/early/first-prototype-grid.jpg)

Early blocks of buildings in Blender, before the city had any style.

![Early building blocks in Blender](/img/candelabra/early/early-blocks.jpg)

The first pathfinding tests over the aerial city, with the grid drawn on top.

![An early pathfinding grid over the city](/img/candelabra/early/early-pathfinding.jpg)

The first time the city ran inside the editor, and a later version with the first interface panels.

![First steps inside the editor](/img/candelabra/early/first-steps-01.jpg)

![A later build, with units, interface and traffic](/img/candelabra/early/first-steps-02.jpg)

I keep these on purpose. They remind me that the game is the product of many small corrections, and they make it easy to spot when a new idea is only a polished version of a bad one.

## Use AI for breadth, then choose

Where AI genuinely helps me is in **exploring**. When I wanted ideas for the main menu, I asked for twenty cinematic frames of the same scene (the crane, the city, different light and camera angles) instead of one. It is far easier to know what you want after seeing twenty things you do not.

![A generated contact sheet of twenty camera and lighting ideas for the main menu](/img/candelabra/early/ai-moodboard.jpg)

The important part is what happens next. A contact sheet like this is **raw material for a decision**: which composition, which mood, what to keep and what to rebuild by hand with the engine's own tools. If you take the first image and call it done, that is the slop. If you use twenty to learn what you like, it is research.

## Build systems that review for you

A second way to avoid slop is to make review cheap, because the more an agent produces, the more you need to look at. Three things help me:

- **Text everywhere.** Projects, scenes, quests and dialogue are text files, so every change shows up as a readable diff that I can reject.
- **Tests that play the game.** The engine can launch scripted scenarios from the command line, with no human input, and write the results to disk. A change that breaks pathfinding, combat or the economy shows up as a failing scenario, not as a feeling.
- **Rules written down next to the code.** If the rules of the game and the architecture are written down, an agent can follow them and I can notice when it does not.

None of this makes the output good on its own. It makes it **checkable**, and checkable is what separates a draft from slop.

![A debug view from the traffic work](/img/candelabra/early/traffic-graph.jpg)

Systems like the traffic simulation are a good example. An agent can write the code for lanes and junctions, but the rules (who yields, how a jam forms, what the player should notice) need someone to care about them, and a way to see whether they hold.

## Make less, finish it

Cutting the first map is the clearest example of something I now apply everywhere. Generation makes *more* nearly free: more units, more districts, more quests, more art. When more is free, **less** becomes the craft. Fewer districts that are properly balanced, fewer quests that connect to each other, fewer interiors that are finished.

The simpler layout is also what let the city grow into the dense, styled one below, because there was room to spend the effort on buildings and streets instead of on the map itself.

![The city in Blender some months in, on the simplified map](/img/candelabra/early/first-city-blender.jpg)

## My checklist

If you build with AI and do not want to ship slop, this is the list I keep next to the editor:

1. **Can I explain why it is like this?** If the only reason is "the model proposed it", I do not ship it yet.
2. **Did I look at it, in the game?** Not in the diff, not in the chat: running.
3. **Can I throw it away?** Dropping the first map was the right call, and nobody else was going to make it.
4. **Is it consistent with the rest?** Slop is often fine alone and wrong in context.
5. **Is there a trail?** Earlier versions, notes, tests. If there is none, nobody is really in charge.

![The Brakeza3D editor in an older build, before most of the current tooling](/img/candelabra/early/old-editor.jpg)

The tools will keep getting faster, and the amount of generic content around us will keep growing. What I find reassuring is that the thing that makes a project feel alive has not changed: somebody cared enough to decide, to cut and to finish it. That part, for now, is still ours.

If you want to see where Candelabra is today, the [making-of](/blog/making-of-candelabra) has recent screenshots, and everything here runs on the open source [Brakeza3D](https://github.com/rzeronte/brakeza3d) engine.
