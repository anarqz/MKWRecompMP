// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Alexandre and contributors. See LICENSE and NOTICE.
// Written by tools/vote/gen_vote_courses.py from games 1.80, 1.90 (race ids
// only): do not edit.
#include "vote_courses.h"

// Per build, per area: its layouts (the base layout first, then AdditionalCourseAttachments) and the game's weight of
// each. The builds differ only in the added layouts.
const struct vote_area VOTE_AREAS_180[VOTE_AREA_COUNT] = {
    {1, {339459791u}, {100}},   // 0 AirshipFortress_00: Race_AirshipFortress_A_00
    {1, {2052230544u}, {100}},   // 1 BigTree_00: Race_BigTree_A_00
    {1, {3313731004u}, {100}},   // 2 Cave_00: Race_Cave_A_00
    {1, {168879634u}, {100}},   // 3 Central_00: Race_Central_A_00
    {3, {3584853675u, 1941138299u, 919561940u}, {100, 38, 38}},   // 4 ChocoMountain_00: Race_ChocoMountain_A_00, Race_ChocoMountain_B_00, Race_ChocoMountain_C_00
    {4, {1941017985u, 904505590u, 4075885343u, 990392801u}, {100, 25, 25, 25}},   // 5 Cinema_00: Race_Cinema_A_00, Race_Cinema_B_00, Race_Cinema_C_00, Race_Cinema_D_00
    {1, {599264269u}, {100}},   // 6 Coaster: Race_Coaster_A_00
    {1, {3867608312u}, {100}},   // 7 DKJungleParkway_00: Race_DKJungleParkway_A_00
    {1, {1036514661u}, {100}},   // 8 DKPass_00: Race_DKPass_A_00
    {1, {4067054273u}, {100}},   // 9 DesertHills_00: Race_DesertHills_A_00
    {1, {214373417u}, {100}},   // 10 DinoBones_00: Race_DinoBones_A_00
    {1, {1180312766u}, {100}},   // 11 DinoDinoJungle_00: Race_DinoDinoJungle_A_00
    {1, {2674855732u}, {100}},   // 12 DonkeyKong: Race_DonkeyKong_A_00
    {1, {2378499820u}, {100}},   // 13 FirstCircuit: Race_FirstCircuit_A_00
    {2, {2691358310u, 2427941388u}, {100, 75}},   // 14 IceBuildings_00: Race_IceBuildings_A_00, Race_IceBuildings_B_00
    {2, {2238595301u, 711631051u}, {100, 75}},   // 15 KoopaTroopaBeach_00: Race_KoopaTroopaBeach_A_00, Race_KoopaTroopaBeach_C_00
    {1, {3615302395u}, {100}},   // 16 LagoonCity_00: Race_LagoonCity_A_00
    {1, {3746963031u}, {100}},   // 17 Lava_00: Race_Lava_A_00
    {1, {2876346275u}, {100}},   // 18 MooMooFarm_00: Race_MooMooFarm_A_00
    {1, {226602232u}, {100}},   // 19 PeachBeach_00: Race_PeachBeach_D_00
    {1, {2523884013u}, {100}},   // 20 RaftingRiver_00: Race_RaftingRiver_A_00
    {1, {2965732580u}, {100}},   // 21 Rainbow_00: Race_Rainbow_A_00
    {4, {3258288584u, 2242582622u, 2522633878u, 3492704955u}, {100, 25, 25, 25}},   // 22 SFCMarioCircuit_00: Race_SFCMarioCircuit_G_00, Race_SFCMarioCircuit_A_00, Race_SFCMarioCircuit_B_00, Race_SFCMarioCircuit_C_00
    {1, {2053114552u}, {100}},   // 23 ShyGuyBazaar_00: Race_ShyGuyBazaar_A_00
    {1, {3353727630u}, {100}},   // 24 SnowMountain_00: Race_SnowMountain_A_00
    {1, {1445105006u}, {100}},   // 25 StormClouds_00: Race_StormClouds_A_00
    {1, {2523339773u}, {100}},   // 26 ToadFactory_00: Race_ToadFactory_A_00
    {1, {15676531u}, {100}},   // 27 WarioShipyard_00: Race_WarioShipyard_A_00
    {1, {2986460902u}, {100}},   // 28 WarioStadium: Race_WarioStadium_A_00
    {1, {633204371u}, {100}},   // 29 WestCity: Race_WestCity_D_00
};

const struct vote_area VOTE_AREAS_190[VOTE_AREA_COUNT] = {
    {2, {339459791u, 3518314155u}, {100, 100}},   // 0 AirshipFortress_00: Race_AirshipFortress_A_00, Race_AirshipFortress_B_00
    {1, {2052230544u}, {100}},   // 1 BigTree_00: Race_BigTree_A_00
    {1, {3313731004u}, {100}},   // 2 Cave_00: Race_Cave_A_00
    {1, {168879634u}, {100}},   // 3 Central_00: Race_Central_A_00
    {3, {3584853675u, 1941138299u, 919561940u}, {100, 38, 38}},   // 4 ChocoMountain_00: Race_ChocoMountain_A_00, Race_ChocoMountain_B_00, Race_ChocoMountain_C_00
    {4, {1941017985u, 904505590u, 4075885343u, 990392801u}, {100, 25, 25, 25}},   // 5 Cinema_00: Race_Cinema_A_00, Race_Cinema_B_00, Race_Cinema_C_00, Race_Cinema_D_00
    {1, {599264269u}, {100}},   // 6 Coaster: Race_Coaster_A_00
    {1, {3867608312u}, {100}},   // 7 DKJungleParkway_00: Race_DKJungleParkway_A_00
    {2, {1036514661u, 204907104u}, {100, 100}},   // 8 DKPass_00: Race_DKPass_A_00, Race_DKPass_B_00
    {2, {4067054273u, 4065453109u}, {100, 100}},   // 9 DesertHills_00: Race_DesertHills_A_00, Race_DesertHills_B_00
    {1, {214373417u}, {100}},   // 10 DinoBones_00: Race_DinoBones_A_00
    {1, {1180312766u}, {100}},   // 11 DinoDinoJungle_00: Race_DinoDinoJungle_A_00
    {1, {2674855732u}, {100}},   // 12 DonkeyKong: Race_DonkeyKong_A_00
    {2, {2378499820u, 1356640547u}, {100, 100}},   // 13 FirstCircuit: Race_FirstCircuit_A_00, Race_FirstCircuit_D_00
    {2, {2691358310u, 2427941388u}, {100, 75}},   // 14 IceBuildings_00: Race_IceBuildings_A_00, Race_IceBuildings_B_00
    {3, {2238595301u, 711631051u, 1739925307u}, {100, 75, 100}},   // 15 KoopaTroopaBeach_00: Race_KoopaTroopaBeach_A_00, Race_KoopaTroopaBeach_C_00, Race_KoopaTroopaBeach_B_00
    {2, {3615302395u, 1491363190u}, {100, 100}},   // 16 LagoonCity_00: Race_LagoonCity_A_00, Race_LagoonCity_B_00
    {1, {3746963031u}, {100}},   // 17 Lava_00: Race_Lava_A_00
    {1, {2876346275u}, {100}},   // 18 MooMooFarm_00: Race_MooMooFarm_A_00
    {1, {226602232u}, {100}},   // 19 PeachBeach_00: Race_PeachBeach_D_00
    {1, {2523884013u}, {100}},   // 20 RaftingRiver_00: Race_RaftingRiver_A_00
    {1, {2965732580u}, {100}},   // 21 Rainbow_00: Race_Rainbow_A_00
    {4, {3258288584u, 2242582622u, 2522633878u, 3492704955u}, {100, 25, 25, 25}},   // 22 SFCMarioCircuit_00: Race_SFCMarioCircuit_G_00, Race_SFCMarioCircuit_A_00, Race_SFCMarioCircuit_B_00, Race_SFCMarioCircuit_C_00
    {2, {2053114552u, 1161979908u}, {100, 100}},   // 23 ShyGuyBazaar_00: Race_ShyGuyBazaar_A_00, Race_ShyGuyBazaar_B_00
    {1, {3353727630u}, {100}},   // 24 SnowMountain_00: Race_SnowMountain_A_00
    {1, {1445105006u}, {100}},   // 25 StormClouds_00: Race_StormClouds_A_00
    {1, {2523339773u}, {100}},   // 26 ToadFactory_00: Race_ToadFactory_A_00
    {1, {15676531u}, {100}},   // 27 WarioShipyard_00: Race_WarioShipyard_A_00
    {2, {2986460902u, 4087228326u}, {100, 100}},   // 28 WarioStadium: Race_WarioStadium_A_00, Race_WarioStadium_G_00
    {1, {633204371u}, {100}},   // 29 WestCity: Race_WestCity_D_00
};

// Every road between two areas (InterStage*), the same in both builds: its race id, the area it leaves and the area it
// leads to.
const struct vote_road VOTE_ROADS[VOTE_ROAD_COUNT] = {
    {4820464u, 29, 12},   // InterStageEx1_WestCityToDonkeyKong_A_00
    {12918326u, 19, 27},   // InterStageEx1_PeachBeachToWarioShipyard_A_00
    {13635747u, 28, 29},   // InterStageEx2_WarioStadiumToWestCity_A_00
    {37163767u, 3, 7},   // InterStageEx1_CentralToDKJungleParkway_A_00
    {61450866u, 7, 16},   // InterStageEx1_DKJungleParkwayToLagoonCity_A_00
    {66706199u, 18, 20},   // InterStageEx1_MooMooFarmToRaftingRiver_A_00
    {73696205u, 18, 2},   // InterStageEx1_MooMooFarmToCave_A_00
    {93199651u, 18, 26},   // InterStageEx1_MooMooFarmToToadFactory_A_00
    {102192674u, 17, 22},   // InterStageEx2_LavaToSFCMarioCircuit_A_00
    {103162984u, 28, 17},   // InterStageEx1_WarioStadiumToLava_A_00
    {117649307u, 20, 24},   // InterStageEx2_RaftingRiverToSnowMountain_A_00
    {145503752u, 12, 29},   // InterStageEx1_DonkeyKongToWestCity_A_00
    {159297183u, 4, 20},   // InterStageEx2_ChocoMountainToRaftingRiver_A_00
    {159617043u, 28, 4},   // InterStageEx1_WarioStadiumToChocoMountain_A_00
    {190640950u, 2, 14},   // InterStageEx2_CaveToIceBuildings_A_00
    {225285611u, 9, 23},   // InterStageEx1_DesertHillsToShyGuyBazaar_A_00
    {234908465u, 24, 14},   // InterStageEx1_SnowMountainToIceBuildings_A_00
    {253890788u, 10, 28},   // InterStageEx2_DinoBonesToWarioStadium_A_00
    {263725299u, 12, 15},   // InterStageEx1_DonkeyKongToKoopaTroopaBeach_A_00
    {269259685u, 0, 17},   // InterStageEx1_AirshipFortressToLava_A_00
    {324941519u, 28, 13},   // InterStageEx1_WarioStadiumToFirstCircuit_A_00
    {330305780u, 1, 5},   // InterStageEx1_BigTreeToCinema_A_00
    {347432023u, 14, 24},   // InterStageEx1_IceBuildingsToSnowMountain_A_00
    {351121998u, 19, 7},   // InterStageEx2_PeachBeachToDKJungleParkway_A_00
    {357754682u, 26, 28},   // InterStageEx1_ToadFactoryToWarioStadium_A_00
    {373217480u, 24, 2},   // InterStageEx1_SnowMountainToCave_A_00
    {374280067u, 0, 10},   // InterStageEx2_AirshipFortressToDinoBones_A_00
    {406533456u, 3, 29},   // InterStageEx1_CentralToWestCity_A_00
    {407450962u, 10, 5},   // InterStageEx2_DinoBonesToCinema_A_00
    {414421991u, 13, 6},   // InterStageEx1_FirstCircuitToCoaster_A_00
    {489783225u, 8, 24},   // InterStageEx1_DKPassToSnowMountain_A_00
    {491921940u, 23, 4},   // InterStageEx2_ShyGuyBazaarToChocoMountain_A_00
    {495436503u, 19, 16},   // InterStageEx1_PeachBeachToLagoonCity_A_00
    {524483458u, 4, 3},   // InterStageEx1_ChocoMountainToCentral_A_00
    {564410287u, 29, 4},   // InterStageEx1_WestCityToChocoMountain_A_01
    {602396188u, 29, 13},   // InterStageEx1_WestCityToFirstCircuit_A_01
    {686877070u, 8, 18},   // InterStageEx2_DKPassToMooMooFarm_A_00
    {702663381u, 8, 27},   // InterStageEx1_DKPassToWarioShipyard_A_00
    {719297009u, 23, 28},   // InterStageEx1_ShyGuyBazaarToWarioStadium_A_00
    {741218338u, 11, 15},   // InterStageEx1_DinoDinoJungleToKoopaTroopaBeach_A_00
    {828917325u, 11, 19},   // InterStageEx2_DinoDinoJungleToPeachBeach_A_00
    {854304886u, 2, 8},   // InterStageEx1_CaveToDKPass_A_00
    {908830342u, 13, 9},   // InterStageEx1_FirstCircuitToDesertHills_A_00
    {924725866u, 8, 2},   // InterStageEx1_DKPassToCave_A_00
    {957490301u, 16, 27},   // InterStageEx1_LagoonCityToWarioShipyard_A_00
    {968653387u, 23, 0},   // InterStageEx1_ShyGuyBazaarToAirshipFortress_A_00
    {1011483544u, 20, 18},   // InterStageEx1_RaftingRiverToMooMooFarm_A_00
    {1064071367u, 7, 11},   // InterStageEx1_DKJungleParkwayToDinoDinoJungle_A_00
    {1089994558u, 2, 1},   // InterStageEx2_CaveToBigTree_A_00
    {1101093782u, 28, 23},   // InterStageEx1_WarioStadiumToShyGuyBazaar_A_00
    {1138861375u, 14, 8},   // InterStageEx1_IceBuildingsToDKPass_A_00
    {1149315270u, 20, 4},   // InterStageEx2_RaftingRiverToChocoMountain_A_00
    {1166310476u, 26, 13},   // InterStageEx2_ToadFactoryToFirstCircuit_A_00
    {1174640275u, 26, 18},   // InterStageEx1_ToadFactoryToMooMooFarm_A_00
    {1194546619u, 13, 28},   // InterStageEx1_FirstCircuitToWarioStadium_A_00
    {1207323157u, 13, 26},   // InterStageEx2_FirstCircuitToToadFactory_A_00
    {1214248505u, 2, 5},   // InterStageEx1_CaveToCinema_A_00
    {1257260030u, 26, 0},   // InterStageEx2_ToadFactoryToAirshipFortress_A_00
    {1292522626u, 15, 7},   // InterStageEx1_KoopaTroopaBeachToDKJungleParkway_A_00
    {1303576921u, 27, 24},   // InterStageEx2_WarioShipyardToSnowMountain_A_00
    {1341380338u, 6, 13},   // InterStageEx1_CoasterToFirstCircuit_A_00
    {1345895530u, 10, 0},   // InterStageEx2_DinoBonesToAirshipFortress_A_00
    {1357595324u, 29, 6},   // InterStageEx1_WestCityToCoaster_A_00
    {1377557408u, 15, 3},   // InterStageEx1_KoopaTroopaBeachToCentral_A_00
    {1384428929u, 2, 18},   // InterStageEx1_CaveToMooMooFarm_A_00
    {1399544997u, 7, 15},   // InterStageEx1_DKJungleParkwayToKoopaTroopaBeach_A_00
    {1416221863u, 2, 24},   // InterStageEx1_CaveToSnowMountain_A_00
    {1417937123u, 5, 2},   // InterStageEx1_CinemaToCave_A_00
    {1434147222u, 6, 4},   // InterStageEx2_CoasterToChocoMountain_A_00
    {1496322506u, 5, 1},   // InterStageEx1_CinemaToBigTree_A_00
    {1519119105u, 24, 22},   // InterStageEx2_SnowMountainToSFCMarioCircuit_A_00
    {1526275404u, 12, 3},   // InterStageEx2_DonkeyKongToCentral_A_00
    {1552290100u, 28, 26},   // InterStageEx1_WarioStadiumToToadFactory_A_00
    {1556554401u, 15, 11},   // InterStageEx1_KoopaTroopaBeachToDinoDinoJungle_A_00
    {1574880977u, 24, 8},   // InterStageEx1_SnowMountainToDKPass_A_00
    {1609678693u, 6, 12},   // InterStageEx1_CoasterToDonkeyKong_A_00
    {1630390600u, 22, 24},   // InterStageEx2_SFCMarioCircuitToSnowMountain_A_00
    {1644922110u, 7, 29},   // InterStageEx2_DKJungleParkwayToWestCity_A_01
    {1645248171u, 0, 26},   // InterStageEx2_AirshipFortressToToadFactory_A_00
    {1653592192u, 10, 22},   // InterStageEx1_DinoBonesToSFCMarioCircuit_A_00
    {1761914725u, 18, 22},   // InterStageEx1_MooMooFarmToSFCMarioCircuit_A_00
    {1774123764u, 2, 20},   // InterStageEx1_CaveToRaftingRiver_A_00
    {1784118881u, 26, 2},   // InterStageEx2_ToadFactoryToCave_A_00
    {1802567733u, 18, 3},   // InterStageEx1_MooMooFarmToCentral_A_00
    {1867503360u, 11, 25},   // InterStageEx1_DinoDinoJungleToStormClouds_A_00
    {1879704728u, 22, 17},   // InterStageEx2_SFCMarioCircuitToLava_A_00
    {1889877738u, 10, 17},   // InterStageEx1_DinoBonesToLava_A_00
    {1890472855u, 27, 16},   // InterStageEx1_WarioShipyardToLagoonCity_A_00
    {1894586968u, 16, 7},   // InterStageEx1_LagoonCityToDKJungleParkway_A_00
    {1958159729u, 3, 4},   // InterStageEx1_CentralToChocoMountain_A_00
    {2005404484u, 20, 3},   // InterStageEx1_RaftingRiverToCentral_A_00
    {2008561079u, 13, 4},   // InterStageEx1_FirstCircuitToChocoMountain_A_00
    {2018097191u, 22, 3},   // InterStageEx2_SFCMarioCircuitToCentral_A_00
    {2027363534u, 1, 10},   // InterStageEx1_BigTreeToDinoBones_A_00
    {2046813648u, 29, 9},   // InterStageEx2_WestCityToDesertHills_A_00
    {2062990169u, 7, 3},   // InterStageEx1_DKJungleParkwayToCentral_A_00
    {2077085283u, 4, 17},   // InterStageEx2_ChocoMountainToLava_A_00
    {2092137524u, 13, 29},   // InterStageEx1_FirstCircuitToWestCity_B_00
    {2141013313u, 20, 2},   // InterStageEx1_RaftingRiverToCave_A_00
    {2152067033u, 26, 17},   // InterStageEx1_ToadFactoryToLava_A_00
    {2175083875u, 8, 20},   // InterStageEx1_DKPassToRaftingRiver_A_00
    {2202790597u, 24, 20},   // InterStageEx2_SnowMountainToRaftingRiver_A_00
    {2213963758u, 0, 28},   // InterStageEx1_AirshipFortressToWarioStadium_A_00
    {2232829136u, 22, 26},   // InterStageEx1_SFCMarioCircuitToToadFactory_A_00
    {2252657563u, 13, 23},   // InterStageEx1_FirstCircuitToShyGuyBazaar_A_00
    {2252930577u, 26, 1},   // InterStageEx2_ToadFactoryToBigTree_A_00
    {2253290386u, 18, 29},   // InterStageEx2_MooMooFarmToWestCity_A_00
    {2264247698u, 20, 7},   // InterStageEx1_RaftingRiverToDKJungleParkway_A_00
    {2279335281u, 3, 18},   // InterStageEx1_CentralToMooMooFarm_A_00
    {2315969464u, 25, 19},   // InterStageEx1_StormCloudsToPeachBeach_A_00
    {2393528195u, 29, 18},   // InterStageEx2_WestCityToMooMooFarm_A_00
    {2401624238u, 4, 28},   // InterStageEx1_ChocoMountainToWarioStadium_A_00
    {2402984303u, 12, 13},   // InterStageEx2_DonkeyKongToFirstCircuit_A_00
    {2404255106u, 17, 0},   // InterStageEx1_LavaToAirshipFortress_A_00
    {2413603492u, 10, 18},   // InterStageEx2_DinoBonesToMooMooFarm_A_00
    {2419985243u, 9, 13},   // InterStageEx1_DesertHillsToFirstCircuit_A_00
    {2450691638u, 4, 26},   // InterStageEx1_ChocoMountainToToadFactory_A_00
    {2454029272u, 28, 0},   // InterStageEx1_WarioStadiumToAirshipFortress_A_00
    {2474712305u, 4, 6},   // InterStageEx2_ChocoMountainToCoaster_A_00
    {2483026592u, 27, 8},   // InterStageEx1_WarioShipyardToDKPass_A_00
    {2486566362u, 12, 9},   // InterStageEx2_DonkeyKongToDesertHills_A_00
    {2489046674u, 3, 26},   // InterStageEx2_CentralToToadFactory_A_00
    {2494695267u, 20, 27},   // InterStageEx2_RaftingRiverToWarioShipyard_A_00
    {2512913477u, 16, 25},   // InterStageEx1_LagoonCityToStormClouds_A_00
    {2529296311u, 1, 26},   // InterStageEx2_BigTreeToToadFactory_A_00
    {2550909692u, 25, 11},   // InterStageEx1_StormCloudsToDinoDinoJungle_A_00
    {2569093950u, 16, 11},   // InterStageEx2_LagoonCityToDinoDinoJungle_A_00
    {2576057437u, 4, 29},   // InterStageEx1_ChocoMountainToWestCity_A_00
    {2581655996u, 26, 3},   // InterStageEx2_ToadFactoryToCentral_A_00
    {2597228223u, 29, 7},   // InterStageEx2_WestCityToDKJungleParkway_A_00
    {2633765678u, 2, 22},   // InterStageEx1_CaveToSFCMarioCircuit_A_00
    {2634640426u, 29, 15},   // InterStageEx1_WestCityToKoopaTroopaBeach_A_00
    {2686810877u, 17, 28},   // InterStageEx1_LavaToWarioStadium_A_00
    {2688497029u, 23, 13},   // InterStageEx1_ShyGuyBazaarToFirstCircuit_A_00
    {2701656067u, 16, 20},   // InterStageEx1_LagoonCityToRaftingRiver_A_00
    {2714200233u, 18, 8},   // InterStageEx2_MooMooFarmToDKPass_A_00
    {2735049991u, 29, 28},   // InterStageEx2_WestCityToWarioStadium_A_00
    {2751767568u, 29, 3},   // InterStageEx1_WestCityToCentral_A_01
    {2766821132u, 19, 11},   // InterStageEx2_PeachBeachToDinoDinoJungle_A_00
    {2811519807u, 7, 25},   // InterStageEx1_DKJungleParkwayToStormClouds_A_00
    {2863843602u, 14, 27},   // InterStageEx1_IceBuildingsToWarioShipyard_A_00
    {2902277708u, 22, 10},   // InterStageEx1_SFCMarioCircuitToDinoBones_A_00
    {2917338362u, 11, 16},   // InterStageEx2_DinoDinoJungleToLagoonCity_A_00
    {2937177322u, 22, 18},   // InterStageEx1_SFCMarioCircuitToMooMooFarm_A_00
    {2949582822u, 22, 2},   // InterStageEx1_SFCMarioCircuitToCave_A_00
    {2974840439u, 2, 26},   // InterStageEx2_CaveToToadFactory_A_00
    {2983494364u, 20, 8},   // InterStageEx1_RaftingRiverToDKPass_A_00
    {3022820095u, 6, 29},   // InterStageEx1_CoasterToWestCity_A_00
    {3030404634u, 14, 2},   // InterStageEx2_IceBuildingsToCave_A_00
    {3044546621u, 9, 6},   // InterStageEx1_DesertHillsToCoaster_A_00
    {3051551639u, 19, 25},   // InterStageEx1_PeachBeachToStormClouds_A_00
    {3065282699u, 14, 20},   // InterStageEx2_IceBuildingsToRaftingRiver_A_00
    {3071658604u, 5, 22},   // InterStageEx1_CinemaToSFCMarioCircuit_A_00
    {3103007339u, 25, 7},   // InterStageEx1_StormCloudsToDKJungleParkway_A_00
    {3113596220u, 5, 24},   // InterStageEx1_CinemaToSnowMountain_A_00
    {3124408573u, 10, 1},   // InterStageEx1_DinoBonesToBigTree_A_00
    {3139211696u, 3, 20},   // InterStageEx1_CentralToRaftingRiver_A_00
    {3214960619u, 3, 15},   // InterStageEx1_CentralToKoopaTroopaBeach_A_00
    {3221511691u, 8, 14},   // InterStageEx1_DKPassToIceBuildings_A_01
    {3242363737u, 0, 23},   // InterStageEx1_AirshipFortressToShyGuyBazaar_A_00
    {3296703095u, 9, 29},   // InterStageEx2_DesertHillsToWestCity_A_00
    {3299525305u, 12, 6},   // InterStageEx1_DonkeyKongToCoaster_A_00
    {3332489598u, 23, 9},   // InterStageEx1_ShyGuyBazaarToDesertHills_A_00
    {3363032337u, 28, 10},   // InterStageEx2_WarioStadiumToDinoBones_A_00
    {3380768937u, 5, 10},   // InterStageEx2_CinemaToDinoBones_A_00
    {3389723332u, 18, 10},   // InterStageEx2_MooMooFarmToDinoBones_A_00
    {3420020763u, 6, 9},   // InterStageEx1_CoasterToDesertHills_A_00
    {3497198545u, 8, 16},   // InterStageEx1_DKPassToLagoonCity_A_00
    {3524769999u, 24, 27},   // InterStageEx2_SnowMountainToWarioShipyard_A_00
    {3549204140u, 17, 26},   // InterStageEx1_LavaToToadFactory_A_00
    {3581585466u, 15, 12},   // InterStageEx1_KoopaTroopaBeachToDonkeyKong_A_00
    {3588114033u, 25, 15},   // InterStageEx2_StormCloudsToKoopaTroopaBeach_A_00
    {3614224962u, 1, 22},   // InterStageEx1_BigTreeToSFCMarioCircuit_A_00
    {3616770148u, 4, 13},   // InterStageEx1_ChocoMountainToFirstCircuit_A_00
    {3623936823u, 26, 22},   // InterStageEx1_ToadFactoryToSFCMarioCircuit_A_00
    {3671070557u, 18, 4},   // InterStageEx1_MooMooFarmToChocoMountain_A_00
    {3770564897u, 4, 23},   // InterStageEx2_ChocoMountainToShyGuyBazaar_A_00
    {3776737408u, 1, 2},   // InterStageEx2_BigTreeToCave_A_00
    {3802258674u, 26, 10},   // InterStageEx1_ToadFactoryToDinoBones_A_00
    {3826488910u, 16, 8},   // InterStageEx1_LagoonCityToDKPass_A_00
    {3828529753u, 11, 7},   // InterStageEx1_DinoDinoJungleToDKJungleParkway_A_00
    {3831668257u, 22, 1},   // InterStageEx1_SFCMarioCircuitToBigTree_A_00
    {3832672483u, 7, 20},   // InterStageEx1_DKJungleParkwayToRaftingRiver_A_00
    {3873840196u, 3, 21},   // InterStageEx1_CentralToRainbow_A_00
    {3914570007u, 27, 20},   // InterStageEx2_WarioShipyardToRaftingRiver_A_00
    {3958572001u, 4, 18},   // InterStageEx1_ChocoMountainToMooMooFarm_A_00
    {3964452615u, 6, 15},   // InterStageEx2_CoasterToKoopaTroopaBeach_A_00
    {3976190831u, 27, 14},   // InterStageEx1_WarioShipyardToIceBuildings_A_01
    {4007248819u, 27, 19},   // InterStageEx1_WarioShipyardToPeachBeach_A_00
    {4017387674u, 26, 4},   // InterStageEx1_ToadFactoryToChocoMountain_A_00
    {4018814823u, 22, 5},   // InterStageEx1_SFCMarioCircuitToCinema_A_00
    {4039752400u, 16, 19},   // InterStageEx1_LagoonCityToPeachBeach_A_00
    {4057129511u, 17, 10},   // InterStageEx1_LavaToDinoBones_A_00
    {4065974436u, 25, 16},   // InterStageEx1_StormCloudsToLagoonCity_A_00
    {4131440333u, 20, 16},   // InterStageEx1_RaftingRiverToLagoonCity_A_00
    {4133863855u, 9, 15},   // InterStageEx2_DesertHillsToKoopaTroopaBeach_A_00
    {4149413875u, 10, 26},   // InterStageEx1_DinoBonesToToadFactory_A_00
    {4179871778u, 15, 29},   // InterStageEx1_KoopaTroopaBeachToWestCity_A_00
    {4216358848u, 24, 5},   // InterStageEx1_SnowMountainToCinema_A_00
    {4235287028u, 7, 19},   // InterStageEx2_DKJungleParkwayToPeachBeach_A_00
    {4240467719u, 17, 4},   // InterStageEx2_LavaToChocoMountain_A_00
    {4289028040u, 14, 16},   // InterStageEx2_IceBuildingsToLagoonCity_A_00
};
