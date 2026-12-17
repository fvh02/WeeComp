// WeeComp: Mii-Editor (Miis.mm)
#pragma once
#import <UIKit/UIKit.h>

UIViewController* MiiListeErstellen(void);
// Mii-Datenbank aus der Sicherung wiederherstellen, falls tvOS den Caches-Ordner geleert hat;
// beim ersten Start die beim Bauen mitgegebene Datenbank (miis.dat) übernehmen
void MiisWiederherstellen(void);
// Pfad des Spielabbilds (Documents oder Bundle), nil wenn keins da ist (main.mm)
NSString* SpielPfad(void);
