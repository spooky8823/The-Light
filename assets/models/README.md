Put these two files here (both CC0 from Quaternius):

  james.glb       <- the character .glb (rigged, animated)
  animations.glb  <- OPTIONAL: separate animation .glb; if absent, animations inside james.glb are used (Kenney packs)

Check the console log on start: it lists every animation name found ("JAMES: anim[i] = ...").
Clip lookup is by name: idle, walk, jog/run, sprint.
