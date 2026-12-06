# James character asset

- `james.fbx` is the authored source model.
- The CMake build converts it to `james.glb` using Blender because raylib 5.5 loads glTF/GLB, not FBX directly.
- The generated GLB is copied beside the game executable to `assets/models/james.glb`.
- If the FBX contains a compatible armature and animation clips, the GLB export preserves them. The runtime searches clip names for idle, walk, jog/run, and sprint.
- `animations.glb` remains an optional separate animation file; if it is absent, the runtime checks the generated `james.glb`.

Install Blender and reconfigure CMake to generate the runtime model. Without Blender, the game still builds and uses the procedural James fallback.
