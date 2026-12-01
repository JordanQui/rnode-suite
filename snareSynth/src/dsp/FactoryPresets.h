// Factory sounds (read only, listed before the user presets). Values on top
// of the parameter defaults. Shared by the plug-in and the offline renderer.
// The first ones follow the snare engines of the MDM1 (studio/modules/drums.scd).
#pragma once

#include <utility>
#include <vector>

#include "Params.h"

namespace snr
{

struct FactoryPreset
{
  const char* name;
  std::vector<std::pair<int, float>> values;
};

inline const std::vector<FactoryPreset>& factoryPresets()
{
  static const std::vector<FactoryPreset> presets = {
    // the default: a wooden snare, membrane model, wires on the resonant head
    {"Init", {}},
    // --- the MDM1 engines ------------------------------------------------
    {"808 Snare", {{model, kHead808}, {tune, 3.3f}, {decay, 3.4f}, {color, 4.f}, {tension, 3.f}, {bend, 1.2f},
                   {bendTime, 3.f}, {stick, 7.f}, {snap, 1.5f}, {wireModel, kWireNoise}, {snappy, 5.5f},
                   {wireDecay, 4.2f}, {wireTone, 6.f}, {wireTension, 1.f}, {shell, 0.f}, {drive, 15.f},
                   {velBend, 0.f}}},
    {"909 Snare", {{model, kHead909}, {tune, 4.f}, {decay, 3.f}, {color, 4.5f}, {tension, 3.f}, {bend, 3.6f},
                   {bendTime, 3.2f}, {stick, 8.5f}, {snap, 5.f}, {wireModel, kWireNoise}, {snappy, 5.2f},
                   {wireDecay, 4.6f}, {wireTone, 5.8f}, {wireTension, 1.f}, {shell, 0.f}, {drive, 45.f}}},
    {"MI Snare", {{model, kHeadMi}, {tune, 4.5f}, {decay, 3.2f}, {color, 4.5f}, {bend, 1.5f}, {stick, 7.f},
                  {snap, 4.f}, {wireModel, kWireNoise}, {snappy, 6.8f}, {wireDecay, 3.8f}, {wireTone, 7.f},
                  {wireTension, 2.f}, {shell, 0.f}}},
    {"Modo Snare", {{model, kHeadModal}, {tune, 4.4f}, {decay, 4.4f}, {color, 3.5f}, {tension, 5.f},
                    {wireModel, kWireWires}, {snappy, 6.f}, {wireDecay, 4.2f}, {wireTension, 5.f},
                    {resoHead, 55.f}, {muffle, 30.f}, {stick, 5.f}}},
    {"EFM Snare", {{model, kHeadFm}, {tune, 5.2f}, {decay, 2.6f}, {color, 5.5f}, {tension, 5.f}, {bend, 0.8f},
                   {stick, 8.f}, {snap, 2.f}, {wireModel, kWireNoise}, {snappy, 5.f}, {wireDecay, 3.4f},
                   {wireTone, 6.5f}, {wireTension, 3.f}, {shell, 0.f}, {drive, 40.f}, {output, 7.8f}}},
    {"SH-4d Snare", {{model, kHeadRing}, {tune, 4.6f}, {decay, 3.f}, {color, 7.f}, {tension, 6.f}, {bend, 1.f},
                     {stick, 7.f}, {wireModel, kWireNoise}, {snappy, 5.f}, {wireDecay, 4.f}, {wireTone, 5.5f},
                     {wireTension, 2.5f}, {shell, 0.f}, {drive, 35.f}, {output, 8.f}}},
    {"Spring Snare", {{model, kHeadMi}, {tune, 4.3f}, {decay, 3.5f}, {color, 4.f}, {wireModel, kWireSpring},
                      {snappy, 6.5f}, {wireDecay, 4.8f}, {wireTone, 5.f}, {wireTension, 5.f}, {shell, 0.f}}},
    // --- acoustic -----------------------------------------------------------
    {"Rimshot", {{model, kHeadModal}, {tune, 5.f}, {decay, 3.6f}, {color, 6.f}, {tension, 6.f}, {stick, 8.5f},
                 {snap, 5.f}, {rim, 7.f}, {wireModel, kWireWires}, {snappy, 5.f}, {wireDecay, 3.8f},
                 {wireTension, 5.5f}, {muffle, 20.f}}},
    {"Piccolo", {{model, kHeadModal}, {tune, 7.f}, {decay, 3.2f}, {color, 4.5f}, {tension, 7.f}, {bend, 1.5f},
                 {stick, 7.5f}, {snap, 4.5f}, {wireModel, kWireWires}, {snappy, 6.5f}, {wireDecay, 3.6f},
                 {wireTone, 7.f}, {wireTension, 6.5f}, {resoHead, 45.f}, {shell, 20.f}}},
    {"Fat Funk", {{model, kHeadModal}, {tune, 3.6f}, {decay, 5.2f}, {color, 2.5f}, {tension, 3.5f}, {bend, 4.f},
                  {bendTime, 5.f}, {stick, 5.5f}, {wireModel, kWireWires}, {snappy, 5.5f}, {wireDecay, 5.f},
                  {wireTone, 4.5f}, {wireTension, 3.5f}, {resoHead, 30.f}, {shell, 55.f}, {drive, 40.f}}},
    {"Brushes", {{model, kHeadModal}, {tune, 4.6f}, {decay, 3.f}, {color, 5.f}, {stick, 0.5f}, {snap, 2.f},
                 {wireModel, kWireWires}, {snappy, 7.5f}, {wireDecay, 5.5f}, {wireTone, 5.f}, {wireTension, 2.f},
                 {muffle, 40.f}, {velStick, 10.f}, {body, 8.f}, {output, 8.5f}}},
    {"Marching", {{model, kHeadModal}, {tune, 6.f}, {decay, 4.f}, {color, 5.f}, {tension, 9.f}, {stick, 9.f},
                  {snap, 6.f}, {wireModel, kWireWires}, {snappy, 8.f}, {wireDecay, 4.f}, {wireTone, 6.5f},
                  {wireTension, 8.f}, {resoHead, 60.f}, {muffle, 5.f}, {flam, 30.f}}},
    {"Dead Tom Snare", {{model, kHeadModal}, {tune, 3.8f}, {decay, 4.f}, {color, 2.f}, {snappy, 2.f},
                        {wireModel, kWireWires}, {wireTension, 7.f}, {muffle, 70.f}, {shell, 70.f}}},
    // --- electronic -----------------------------------------------------------
    {"Trap Snap", {{model, kHead909}, {tune, 6.f}, {decay, 1.8f}, {color, 6.f}, {bend, 2.5f}, {bendTime, 2.f},
                   {stick, 9.f}, {snap, 6.f}, {wireModel, kWireNoise}, {snappy, 6.5f}, {wireDecay, 2.8f},
                   {wireTone, 6.8f}, {wireTension, 1.f}, {shell, 0.f}, {drive, 60.f}, {spread, 35.f}, {output, 8.f}}},
    {"Laser Snare", {{model, kHeadFm}, {tune, 6.f}, {decay, 3.5f}, {color, 8.f}, {tension, 7.3f}, {bend, 7.f},
                     {bendTime, 4.f}, {wireModel, kWireSpring}, {snappy, 4.f}, {wireTension, 8.f}, {shell, 0.f}, {output, 8.f}}},
    // the Evolver distortion stage: driven hard, the gate chops the tail
    {"Gated Snare", {{model, kHead808}, {tune, 3.6f}, {decay, 5.5f}, {color, 5.f}, {wireModel, kWireNoise},
                     {snappy, 7.f}, {wireDecay, 7.f}, {wireTone, 5.f}, {shell, 0.f}, {distortion, 60.f},
                     {output, 6.f}}},
    {"Pressure Snare", {{model, kHeadModal}, {tune, 4.5f}, {decay, 6.f}, {wireDecay, 6.f}, {touchDepth, 100.f},
                        {touchTime, 65.f}, {envMode, kEnvGate}}},
  };
  return presets;
}

} // namespace snr
