# TODO

dbDeleteImage ✔

dbSpriteImage ✔
dbCloneSprite ✔
dbHideSprite ✔
dbDeleteSprite ✔
dbSetSpriteFrame ✔
dbSetSpritePriority ✔
dbSpriteFrame ✔
dbSpriteVisible ✔
dbShowSprite ✔
dbSetSpriteTextureCoord ✔
dbSizeSprite ✔ (display size only, works with dbSetSpriteTextureCoord)
dbPlaySprite ✔ (iDelay in milliseconds)

##### DBPRo behaviour

Tested with DBPro v1.0.7

print command text behind image ✔
draw textures outside while loop
restructure sprite to be linked to images instead of being standalone ✔
sync currentFrame with sprite x y frame ✔

##### Open

dbSpriteHit -- currently the same as dbSpriteCollision (DBPro only reports the first frame of a hit)
sprite collision ignores rotation
dbPasteImage transparency flag is ignored
dbInput, 3D sound, CD music not implemented
examples still to port: Sprite Showcase, Image Showcase (2D); 3D Objects, Terrain, Shaders, Game Level need 3D
