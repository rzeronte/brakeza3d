/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */
//
// Created by eduardo on 13/05/23.
//

#ifndef BRAKEZA3D_SWARM_H
#define BRAKEZA3D_SWARM_H


#include <vector>
#include "Object3D.h"
#include "Cube3D.h"

class SwarmObject
{
public:
    SwarmObject();

    explicit SwarmObject(Object3D *object) : object(object) {}
    Object3D *object;
    Vertex3D velocity;
    [[nodiscard]] Object3D* getObject() const { return object; }
};

class Swarm : public Object3D {
    AABB3D aabb;
    std::vector<SwarmObject*> objects;
    std::vector<SwarmObject*> predators;

    bool debug = false;

    Vertex3D minBounds;
    Vertex3D maxBounds;

    float separationWeight = 0.9f;
    float alignmentWeight = 0.8;
    float cohesionWeight = 0.6f;

    float neighborDist = 0.3;

    float maxSpeed = 0.1f;
    float centerThreshold = 1.0;

    float velocityBoidsFactor = 2.0;

    float predatorThreshold = 3.0f;
    float predatorAvoidanceWeight = 30.0;
    // Un boid que huye de un depredador puede superar maxSpeed por este factor (1 = sin pánico).
    // Sin él la huida quedaba recortada por limitVelocity() al mismo tope que el paseo normal.
    float predatorPanicSpeedFactor = 2.0f;

    float globalBiasSeparation = 1;
    float globalBiasAlignment = 1;
    float globalBiasCohesion = 1;
    float centerAttractionWeight = 1.0;

    float turnFactor = 0.1f;

    Vertex3D size;

    // Modo "suelo" (RTS): los boids solo se mueven en el plano XZ (su Y no cambia), no se les cambia la escala al crearlos y no se giran solos
    // (el script les pone la orientacion con la velocidad de SwarmObject). Por defecto apagado: el comportamiento de siempre.
    bool planarXZ = false;

    float resolveRetryTimer = 0.0f;   // reintento de resolvePendingMembers mientras falten miembros

    std::vector<std::string> pendingBoidNames;
    std::vector<std::string> pendingPredatorNames;
public:
    Swarm(Vertex3D position, Vertex3D size);

    void updateBoids();
    void separation(SwarmObject *swarmObject, std::vector<SwarmObject*> &objects, float weight) const;
    void alignment(SwarmObject *object, std::vector<SwarmObject*> &objects, float weight) const;
    void cohesion(SwarmObject *swarmObject, std::vector<SwarmObject*> &objects, float weight) const;
    void limitVelocity(SwarmObject *object, float speedFactor = 1.0f) const;
    void updateBounds();
    void onUpdate() override;
    // keepScale = true: no se pisa la escala del objeto (por defecto se fija a 0.5 como siempre)
    SwarmObject* createBoid(Object3D *object, bool keepScale = false);
    // Depredador a partir de un objeto (un vehiculo): los boids huyen de el. Devuelve el miembro para poder quitarlo con removePredator.
    SwarmObject* createPredator(Object3D *object);
private:
    Vertex3D randomVertexInsideAABB();
public:
    ObjectType getTypeObject() const override;
    GUIType::Sheet getIcon() override;
    void attractTo(SwarmObject *swarmObject, Vertex3D center, bool ignoreThresold, float weight) const;
    // true si hay algún depredador dentro de predatorThreshold (el boid está huyendo)
    bool avoidPredators(SwarmObject *swarmObject);
    void checkBoundsAndAdjustVelocity(SwarmObject* swarmObject);
    void addPredator(SwarmObject *o);
    void reset();
    // ---- Ajustes desde scripts (Lua) ----
    void setPlanarXZ(bool v) { planarXZ = v; }
    void setSize(const Vertex3D &s) { size = s; updateBounds(); }
    void setFlockWeights(float separation, float alignment, float cohesion) { separationWeight = separation; alignmentWeight = alignment; cohesionWeight = cohesion; }
    void setNeighborDist(float v) { neighborDist = v; }
    void setMaxSpeed(float v) { maxSpeed = v; }
    void setVelocityFactor(float v) { velocityBoidsFactor = v; }
    void setTurnFactor(float v) { turnFactor = v; }
    void setCenterAttractionWeight(float v) { centerAttractionWeight = v; }
    void setPredatorParams(float threshold, float avoidanceWeight, float panicSpeedFactor) { predatorThreshold = threshold; predatorAvoidanceWeight = avoidanceWeight; predatorPanicSpeedFactor = panicSpeedFactor; }
    void setDebug(bool v) { debug = v; }
    [[nodiscard]] int getBoidCount() const { return (int) objects.size(); }
    [[nodiscard]] int getPredatorCount() const { return (int) predators.size(); }
    void removeBoid(SwarmObject *o);
    void removePredator(SwarmObject *o);
    // quiet = no registrar en el log los miembros que aún no existen (reintentos periódicos)
    void resolvePendingMembers(bool quiet = false);
    [[nodiscard]] bool hasPendingMembers() const { return !pendingBoidNames.empty() || !pendingPredatorNames.empty(); }
    void DrawPropertiesGUI() override;
    static void updatePosition(SwarmObject *o, float weight);

    friend class SwarmGUI;
    friend class SwarmSerializer;
};


#endif //BRAKEZA3D_SWARM_H
