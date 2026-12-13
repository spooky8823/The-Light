# James character asset

- `james.glb` is the runtime character model. It is committed here and loaded directly by raylib; no Blender installation or build-time conversion is needed.
- `james.fbx`, if retained, is the editable source asset only. The game does not read it.
- The runtime scales the model to approximately 1.8 metres tall and places its feet on the ground.
- Animations embedded in `james.glb` are loaded from that same file. The runtime searches clip names for idle, walk, jog/run, and sprint.
- If the model fails to load, the game exits with a clear error instead of silently substituting the old procedural character.

Keep `james.glb` at this exact path: `assets/models/james.glb`.

# Truck asset

- `james_truck.glb` is the drivable truck ("Rusty Abandoned Truck with Interior - Game Ready" by Rashad Ibrahimli, CC-BY-4.0, https://sketchfab.com/3d-models/rusty-abandoned-truck-with-interior-game-ready-68f715c39c07464db59e099bb8dc2d4e). Keep the attribution when distributing.
- It is loaded directly by raylib at runtime. If it cannot be loaded the game still starts, without the truck.
- raylib bakes every node's transform into the vertices, so `src/truck.hpp` finds the moving parts **by node name** and reads their pivots back from the glTF. The names it looks for (matched case-insensitively, anywhere in the name):
  - wheels: `teker`, `wheel`, `tire`, `tyre` (exactly four, two axles)
  - doors: `qapi`, `door` (but not `baqaj`/`trunk`/`tail`); the hinge is the node origin and must lie on a vertical axis at the door's front edge
  - steering wheel: a node whose name starts with `rol`, or contains `steer`; the node origin is the hub and its thinnest local axis is the shaft
  - the side the steering wheel is on decides which door James uses
- The model is ~30 units long; `Truck::kScale` (0.19 m per unit) turns it into a ~5.7 m pickup. The seat, pedal and hand positions in `truck.hpp` are measured from this exact model, so if the model is replaced they need re-measuring.
- Only the albedo texture is used by the game's unlit renderer. The GLB also carries normal and metal/rough maps (three 4096x4096 PNGs); raylib loads them and the game immediately frees them. Stripping them from the GLB would cut the file from ~39 MB to ~11 MB and speed up start-up.