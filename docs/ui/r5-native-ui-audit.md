# R5 native touchscreen audit

| Screen | Current behavior | Follow-up |
|---|---|---|
| Home status | The native refresh hook updates the stock captions and skips stock filament updates. The filament indicators are direct children of the stock button and use the button's original background and click binding. | Check first paint when returning Home from Settings and after a print ends. |
| Filament settings | WM+ keeps the stock page and applies geometry to its widgets. The ACE overview uses the stock card background and reuses each head’s number icon in its tab. Tools displays loaded material using the stock material label. Load and unload use managed procedure panels. | Check page switches and ownership changes for a visible stock panel before the managed panel appears. |
| Numeric keypad | WM+ edits the stock Cancel and Save keys in place, hiding the baked images and attaching text labels to the keys. | Check contrast and caption alignment on the touchscreen. |
| Print preview | WM+ binds to the stock preview constructor, reuses stock controls, and manages the filament rows. The source picker mounts directly in the stock Preview card. It and the enlarged thumbnail view temporarily hide the preview contents and restore their prior visibility on close. | Check first paint and input ownership for local and USB previews. |
| About | The constructor adds a row to the native scroll list. Diagnostics uses the native content background and hides the ordinary About rows until close. | Check the title and release caption with a long build identity. |
| Maintenance and calibration | WM+ retains the stock constructor where it also queues calibration work. Maintenance results reuse the stock card and header title when identified. The result body and action are added inside the card, which temporarily hides its other controls. | Identify presentation-only hooks before attempting to remove duplicate construction. |
| Print preparation | The progress view uses the stock Home card and temporarily hides its ordinary contents. | Check the switch from preparation to the live print display on the touchscreen. |
| Print cancel | WM+ consumes the stock confirmation action and hides its popup when managed progress takes over. | Check that closing or reopening the progress panel cannot reactivate the retired stock confirmation. |

First-paint and input checks require the touchscreen. Replacing a constructor
that also queues a printer action requires separate tests of that action.
