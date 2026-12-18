# New 3DS graphics roadmap

These ideas are planned for evaluation after 0.4.0. Start with the first two together so the player sees a response both at the light source and on nearby surfaces.

| Priority | Effect | First scenes to check | Expected cost |
| --- | --- | --- | --- |
| 1 | Soft halos around lamps and neon signs | Night streets, subway entrances and the club | Low. Limit screen coverage and hide halos behind walls. |
| 2 | Light from shots, fire and explosions on floors and walls | The gas cylinder firefight and the burning restaurant | Moderate. Limit the number of sources and clip light to visible surfaces. |
| 3 | View-dependent highlights on wet pavement, tile and metal | Streets, subway and elevators | Moderate. Use masks on selected materials. |
| 4 | Character silhouette shadows | Stairs, railings and moving cranes | High. Try the two nearest characters first. |
| 5 | Low-resolution bloom | Neon signs and bright effects in dark rooms | High. Check extra passes per eye and preserve reticle contrast. |

Compare identical routes in 2D and stereo on real hardware. Track average frame time, frames over 20 ms and free memory in combat. Keep campaign sky fog and the tested transparency order. Verify Old 3DS separately.
