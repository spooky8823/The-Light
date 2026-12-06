# James character asset

- `james.glb` is the runtime character model. It is committed here and loaded directly by raylib; no Blender installation or build-time conversion is needed.
- `james.fbx`, if retained, is the editable source asset only. The game does not read it.
- The runtime scales the model to approximately 1.8 metres tall and places its feet on the ground.
- Animations embedded in `james.glb` are loaded from that same file. The runtime searches clip names for idle, walk, jog/run, and sprint.
- If the model fails to load, the game exits with a clear error instead of silently substituting the old procedural character.

Keep `james.glb` at this exact path: `assets/models/james.glb`.
