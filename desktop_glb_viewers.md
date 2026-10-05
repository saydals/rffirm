# Desktop GLB Viewers

Based on my search, here are desktop applications (not web-based) that can view GLB files:

## 1. **gld-gltf-3d-viewer** (Mrroboto9819)
- **Platform**: Windows, macOS, Linux
- **Technologies**: Rust + Tauri + React + Three.js
- **Key Features**:
  - Single ~15MB native binary (no Electron)
  - Recursive folder scanning with search filter
  - Shows mesh/material/animation metadata
  - Orbit/pan/zoom with Three.js viewport
  - "Rigged" badge for skinned meshes
  - Native OS window with taskbar icon
- **License**: MIT

## 2. **SwiftMesh** (somertang)
- **Platform**: Windows, macOS
- **Technologies**: Electron + React + Three.js + Vite
- **Supported Formats**: .glb, .gltf, .obj, .fbx
- **Key Features**:
  - Inspect scene data (hierarchy, textures, materials, geometries)
  - Record turntable videos or stills
  - Annotate and measure
  - Adjust lighting, camera settings
  - Multiple theme options
- **License**: MIT

## 3. **glb-viewer** (CBGcor)
- **Platform**: Windows only
- **Technologies**: Python + PySide6 + PyVista/trimesh
- **Key Features**:
  - Folder browser with model list
  - 3D preview with rotation/pan/zoom/scale
  - Lighting and grid floor display
  - FBX export (supports Blender, Assimp, or built-in converter)
  - Search through model list
- **Dependencies**: Python 3.10+
- **License**: MIT

## 4. **NextGIS Desktop GL Viewer** (nextgis)
- **Platform**: Cross-platform (Qt)
- **Technologies**: C++
- **Key Features**: Geodata viewer with GLB support

## 5. **AI Model Workbench** (flash555588)
- **Platform**: Obsidian desktop plugin
- **Technologies**: Obsidian plugin with Babylon.js
- **Supported Formats**: GLB, GLTF, STL, OBJ, SPLAT

## Recommendations

| Use Case | Recommended Viewer |
|---|---|
| **Cross-platform (Win/Mac/Linux)** | `gld-gltf-3d-viewer` - native, lightweight, no installation needed |
| **Feature-rich inspection** | `SwiftMesh` - scene data inspection, measurements, turntable recording |
| **Windows-only with FBX export** | `glb-viewer` (Python-based) |
| **Quick inspection without install** | `gld-gltf-3d-viewer` (single binary, just run the exe/dmg)