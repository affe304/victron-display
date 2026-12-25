# Spruce Hill Victron Bridge

Hette Victron Display (Victron-skärm) fram till 1.5.0. Från 1.5.0 heter skärmen, dess eget WiFi-nät och
webbsidan **Spruce Hill Victron Bridge**, och adressen är http://sprucehill.local (förut victrondisplay.local).
Uppdateringarna kommer från samma ställe som förut, så en skärm med en äldre version hittar 1.5.0 som vanligt.

Freenove FNK0104S (ESP32-S3, 4,0" pekskärm) som läser Victron-enheter via Bluetooth (Instant Readout)
och visar dem. Den skickar också värdena på NMEA 2000 och till en Cerbo GX, precis som Victron WiFi Bridge
(koden kommer därifrån). Den kan bara läsa enheterna, inte styra dem.

**Inte provad på hårdvara.** Firmwaren bygger och testerna går igenom, men ingenting har körts på kortet.
Se "Det här är inte kontrollerat" längst ner.

## Skärmen
- **Översikt** (från 1.1.0 ett flöde som på Cerbons översikt, design 7b/7c): till vänster det som laddar (rutan
  **Motor** och, när en regulator finns, **Sol**), i mitten **Batteri**, till höger **Förbrukare**. Linjerna mellan
  rutorna blir blå med en vit prick som rör sig när energi flyter, annars grå. Har båten bara motor eller bara sol står
  den rutan ensam i mitten till vänster. Batteriets ruta fylls blå nerifrån till laddnivån, med laddnivån (SoC) från
  SmartShunt, om det laddas (grönt), laddas ur (brunt) eller vilar (grått), hur länge det räcker (TTG, bara när det
  laddas ur), längst ner spänning och ström, förbrukade Ah sedan fullt (från SmartShunten) och startbatteriet.
  **Förbrukare** räknas fram: motorladdningen (Orion XS ut) plus solen minus det som går in i batteriet. Orion-Tr tar
  från batteriet och räknas därför in av sig själv. En laddare som inte mäts (landström) gör siffran för låg; blir
  den under noll visas "–".
- **DC-DC-laddare** (Orion XS och Orion-Tr, 1.2.6): som på Cerbo GX antas varje laddare ladda servicebatteriet
  från motorns generator och räknas in i rutan Motor. På laddarens sida, raden **Laddar**, kan det ändras till
  **Annat batteri** (t.ex. bogpropellerns eller startbatteriet); då räknas den inte i Motor, och tar den från
  servicebatteriet mäter SmartShunten det som en del av Förbrukare. Orion-Tr skickar ingen ström: laddar den
  servicebatteriet räknas den in i antalet i Motor men inte i amperen, och sidan säger att Motor och Förbrukare
  då visar mindre. (Ersätter 1.2.2-1.2.5:s val för Orion-Tr; de läses inte.)
- **Landström** (1.3.0): landströmsladdare med Instant Readout (Blue Smart IP22/IP65/IP67, Phoenix Smart IP43)
  får en egen ruta till vänster, **Landström**, med strömmen från första utgången (servicebatteriet), läget och
  AC-strömmen. Med motor, sol och landström blir rutorna lägre så att alla tre får plats, var och en med sin linje
  till batteriet. Landströmmen räknas in i Förbrukare. Laddarens Bluetooth är av utan landström: då står "Av ·
  Ingen landström", utan varning och utan röst. Raden **Laddar** finns även här (Servicebatteri eller Annat
  batteri). Landström finns ännu inte i Historik. MultiPlus och Quattro (VE.Bus) ingår inte.
- **Tryck på en ruta** i översikten (1.2.1) för att se dess enheter: Motor visar Orion XS, Batteri SmartShunten och
  batterierna (SuperPack), Sol regulatorerna och Förbrukare Orion-Tr och det övriga. Är det bara en enhet öppnas den
  direkt. Tillbaka går till översikten. Status uppläst: högtalarknappen på SmartShuntens sida. Larmet tystas med
  den röda raden. TTG är dämpad:
  SmartShuntens egen siffra jämnas ut över cirka 5 minuter (som strömmen, inte som tiden), så ett kylskåp som
  slår av och på inte flyttar den flera timmar, och den avrundas grövre ju längre den är (minuter under en timme,
  5 min under 10 h, 15 min under 2 dygn, hela timmar därefter). En kort laddning under 2 minuter nollställer
  inte dämpningen. SmartShunten har också en egen inställning i VictronConnect för hur länge den medelvärdesbildar.
  **Startbatteriet** visas längst ner i batteriets ruta, bara när SmartShuntens aux-ingång är inställd på startbatteri
  (värdet finns i instant readout). Annars syns ingen rad för startbatteriet. Batteriet
  "vilar" när strömmen åt något håll är under tröskeln, 1,0 A som standard. Den ställs in på SmartShuntens sida i
  Meny (Vila under: 0,2 till 10 A). Det krävs 70 % av tröskeln för att gå tillbaka till vila, så ordet inte fladdrar.
  Och **Motor**:
  alla Orion XS ihop (den stora siffran är summan, raderna under visar antal och läge, t.ex. "2 st · Bulk", och varje
  laddares ström, "21,3 + 20,8 A"), "Av" och "2 st redo" när motorn står.
- **Sol** (en egen flik efter Översikt, som bara finns när en solcellsregulator är tillagd i Meny): alla
  regulatorer ihop. Effekten nu (W) stort, läget (Bulk, Absorption, Float), strömmen till batteriet och dagens
  skörd (kWh, regulatorernas egen räknare). Till höger de senaste 24 timmarna ur historiken med skörd och högsta
  effekt; tryck på grafen för att öppna den stort under Historik. Är en regulator tyst eller har fel står det under.
  Tas den sista regulatorn bort försvinner fliken och knappen Sol under Historik.
- **Historik** (fliken före Meny), som Victrons VRM: välj **SoC**, **V** (servicebatteriet, och
  startbatteriet i grått när SmartShunten mäter det), **A** (laddning grönt, urladdning brunt), **Motor** (Orion XS) eller **Sol** (när en
  regulator finns), över **24 h**,
  **7 d** eller **30 d**. Ljusgrön bakgrund där motorn laddade. Under grafen: lägst och högst, eller laddade och
  förbrukade Ah och de högsta strömmarna för perioden. Var 5:e minut sparas medelvärdet av varje sekund, och för
  spänning, ström, motorladdning och solkraft även den lägsta och högsta sekunden: en kort topp syns som ett
  ljust streck i grafen och kommer aldrig bort. Laddade och förbrukade Ah räknas sekund för sekund. Sparas i kortets
  lediga flashminne (räcker cirka 10 månader) och finns kvar efter omstart och uppdatering. Solkraften
  (alla regulatorer ihop) sparas hela tiden, så grafen har värden från första stund en regulator finns. Klockan tas från NMEA 2000 (PGN 126992, från GPS eller plotter) eller
  från internet. Utan klocka räknas punkterna bakåt 5 minuter styck, så tid då skärmen var avstängd trycks ihop.
- **Meny**: enhetslista som på Cerbon. Varje rad visar läge och värden, med fel i rött. Tryck på en rad för detaljer.
  Batterierna (SuperPack NG) visar felet i klartext, till exempel "E-B44 Säkerhetsspärr" eller "A-B01 Låg cellspänning".
  Meny-fliken får en röd prick när något är fel.
- **+ Lägg till** i enhetslistan: välj en Victron-enhet som hörs i närheten och skriv in nyckeln (0–9, A–F).
  Skärmen provar nyckeln mot det enheten sänder innan den sparas.
- **Byt ut** (1.6.0), på en enhets sida bredvid Ta bort: när en enhet gått sönder och byts mot en ny av samma sort
  (en SuperPack, en SmartShunt). Skärmen visar de nya enheterna av samma sort som hörs (alla, om den gamlas sort inte
  är känd), man väljer den nya och skriver in dess nyckel. Den nya tar den gamlas plats: **samma namn, samma
  NMEA 2000-instans** (plottrarna visar den som förut) och samma val under Laddar. Bara MAC-adressen och nyckeln byts.
  Nyckeln provas mot det den nya sänder, och en enhet av en annan sort eller en som redan är tillagd godtas inte.
  På webbsidan: öppna enheten, välj den nya under **Bytt mot en ny enhet** och klistra in dess nyckel. På Cerbon blir
  den nya en ny enhet (Cerbon känner igen enheterna på MAC-adressen). Säkerhetskopian på SD-kortet uppdateras.
- **Inställningar**: WiFi, NMEA 2000, språk (engelska, svenska eller finska), ljus, färger,
  skärmsläckare, vänd skärmen, röst och volym.
- **Färger** (1.5.0): Inställningar › Ljus › knappen med temats namn öppnar en sida med sex teman, var och en som en
  liten bild av översikten i sina egna färger. Ett tryck väljer. **Dag** och **Natt** (som förut), **Röd natt**
  (bara rött på svart, inget vitt: ögonen behåller mörkerseendet, som instrumenten på natten), **Hav** (mörkblått),
  **Sand** (varmt och ljust) och **Solljus** (svart på vitt med starka färger, för stark sol). Alla sidor ser
  likadana ut i alla teman, översiktens energiflöde också; bara färgerna byts. Ingår i säkerhetskopian. En
  säkerhetskopia från före 1.5.0 ger Dag eller Natt.
- **Larm vid låg laddnivå**: under nivån som ställs in på SmartShuntens sida i Meny (**Larm under**: av, 10–50 %,
  20 % som standard) piper skärmen tre gånger och säger "Alarm. Battery at 18 percent", visar en röd list på
  Översikt och tänds om den var släckt. Larmet upprepas var 5:e minut tills någon trycker på listan (eller på
  batterisiffran). Det upphör när laddnivån är 3 % över nivån. Pipet hörs även när rösten är avstängd.
  Via USB-porten ger `b` ett pip, för att prova högtalaren.
- **Larm för startbatteriet** (1.4.0): när SmartShuntens aux-ingång mäter startbatteriet. Under nivån på
  SmartShuntens sida (**Startlarm under**: av, 11,0–12,8 V, 12,0 V som standard) i mer än en minut (inte när motorn
  startas) piper skärmen och säger "Alarm. Starter battery at 11 point 8 volts", visar en röd list "Startbatteriet
  under 12,0 V · tryck för att tysta" och startbatteriets värde i rött. Igen var 5:e minut tills någon trycker. Det
  slutar 0,2 V över nivån. Ingår i säkerhetskopian.
- **Skärmsläckare** ("Skärm av"): efter 1, 2, 5 (standard), 10 eller 30 minuter utan tryck släcks skärmen, eller aldrig.
  Första trycket tänder den bara (trycker inte på något) och visar Översikt. Den tänds också av sig själv vid ett nytt
  larm eller fel, låg laddnivå, eller när motorn börjar ladda.
- **Demoläge** (knappen **Demo** uppe till höger i Inställningar, **Avsluta demo** för att stänga av): skärmen visar
  påhittade enheter, för att visa den utan båt, till exempel på en mässa. En SmartShunt, två Orion XS, en Orion-Tr,
  fyra SuperPack NG och två solcellsregulatorer, vars värden går runt på 4 minuter: vid ankar (urladdning), motorn
  går (pulserar), och solen (SuperPack 3 varnar då för hög temperatur, så man ser hur ett fel ser ut). Historiken
  visar påhittade 30 dagar med motor varje morgon och sol de flesta dagar. Ett orange **DEMO** står hela tiden
  ovanför flikarna, och det går inte att lägga till eller ta bort enheter. Bara skärmen visar demon: NMEA 2000,
  Cerbon, rösten, larmet vid låg laddnivå och den riktiga historiken fortsätter med de riktiga enheterna. Demoläget
  är kvar efter omstart. Via USB-porten slår `d` på och av det.
- Kortets RGB-lysdiod (på baksidan, GPIO 42) släcks vid start. Ingen styrde den förut, så den kunde lysa i någon
  färg, oftast blått, av brus på dataledningen när kortet fick ström.
- Utseendet (1.1.0) följer designen 7b/7c på designytan: varmgrå botten, vita rutor med tunna blågrå kanter
  (blå när något är igång), typsnittet Inter med lätta siffror, och flikarna nere som rutor med ikon. Alla sidor har
  samma stil: Sol, Historik, enhetslistan, en enhets sida (värdena i rutor, tre i bredd), Inställningar, WiFi,
  tangentbordet, nyckeln, startbilden (logga, stapel och vad den gör) och uppdateringen. Nattläget är samma sak i mörkt.

## Säkerhetskopia (från 1.2.0)
Så att en trasig skärm kan bytas utan att någon lägger in alla enheter igen.
- **Vad**: enheterna med MAC, nyckel, namn och instans, och alla inställningar (språk, ljus, larm, NMEA 2000,
  Cerbons IP och WiFi med lösenord). Inte historiken. Filen innehåller alltså nycklarna och WiFi-lösenordet: förvara
  kortet och filen därefter.
- **SD-kort** i facket på baksidan (FAT32): skärmen sparar `victron-display-backup.json` där av sig själv några
  sekunder efter att en enhet eller inställning ändrats, och vid start om kortet saknar den.
- **Byt skärm** (1.6.1), på sidan Säkerhetskopia: när skärmen själv krånglar. Frågar först, sparar sedan en ny
  säkerhetskopia på SD-kortet direkt (även över en annan skärms) och visar stegen: stäng av, flytta kortet, starta
  den nya och tryck Återställ. Utan SD-kort säger den att man ska sätta i ett, eller ladda ner kopian på webbsidan.
  Är skärmen helt död räcker kopian som redan ligger på kortet: den sparas av sig själv vid varje ändring.
- **Byta skärm**: flytta SD-kortet till den nya skärmen (med 1.2.0 eller senare). Har den inga enheter står det
  **Säkerhetskopia hittad på SD-kortet** i enhetslistan med knappen **Återställ**. Den frågar en gång till (hur många
  enheter och när den sparades), Ja, skärmen startar om och allt är som förut.
- **Dubbel bekräftelse** (1.5.1): **Återställ** (på sidan Säkerhetskopia och i en ny skärms enhetslista),
  **Spara nu** över en annan skärms säkerhetskopia och **Fabriksåterställning** frågar alltid en gång till i en ruta
  över sidan: vad som händer, **Avbryt** till vänster och ett rött **Ja, återställ** / **Ja, ersätt** / **Ja, radera**
  till höger. Ja sitter inte där det första trycket var, så två tryck på samma ställe gör ingenting, och medan rutan
  är uppe går inget annat på sidan att trycka på. Släcks skärmen stängs rutan. På webbsidan frågar både Återställ
  från fil och Fabriksåterställning en gång till innan något görs.
- **Fabriksåterställning** (1.5.0): uppe till höger på sidan Säkerhetskopia, med frågan ovan. Raderar enheterna, nycklarna, alla inställningar, WiFi och historiken och
  startar om som ny, på engelska. **Säkerhetskopian på SD-kortet ligger kvar**, så den kan läsas tillbaka med
  Återställ. Finns också på webbsidan under Säkerhetskopia (frågar en gång till). Historikens flashminne raderas
  helt, vilket tar några sekunder innan omstarten.
- **Skyddet**: en skärm skriver av sig själv bara över en säkerhetskopia som den gjort själv (eller återställt från).
  Den gamla skärmens kopia på kortet skrivs alltså inte över av den nya, inte ens om någon lägger till en enhet
  först. Den nya skärmen kan ersätta den först med **Spara nu**, och då bara efter frågan.
- **På skärmen**: Meny › Inställningar › **Säkerhetskopia**: vad kortet har (aktuell, äldre, från en annan skärm,
  ingen), **Spara nu** och **Återställ** (med frågan, se Dubbel bekräftelse). Utan kort: **Titta igen**.
- **På webbsidan**: Inställningar › Säkerhetskopia: **Ladda ner säkerhetskopia** (filen till telefonen,
  `spruce-hill-backup.json`) och **Återställ** från en fil. Fungerar utan SD-kort. Filen på SD-kortet heter som
  förut, så en äldre skärm kan läsa den.
- Kortet läses med SDMMC i 1-bitsläge på GPIO 38 (CLK), 40 (CMD) och 39 (D0), som Freenove anger för
  FNK0104-korten. GPIO 38-41, 47 och 48 kan därför inte väljas för CAN-kortet.

## Rösten (engelska, även när skärmen är på svenska eller finska)
- Tryck på laddnivån: "Battery at 78 percent. Engine charging, 42 amps."
- Ett nytt fel eller larm sägs en gång: "Alarm. Battery 3, low cell voltage."
- Laddnivån under 30, 20 och 10 % sägs en gång var.
- Inget sägs de första 25 sekunderna efter start, medan enheterna hittas.

Klippen är inspelade i förväg med Kokoro (rösten af_heart) och ligger i firmwaren, så det behövs inget internet.

## WiFi
WiFi är **av** som standard, eftersom det drar ström. Allt om WiFi finns i en egen meny: Meny → Inställningar → **WiFi**.
- **Av / På 30 min / Alltid på**. På 30 minuter förlängs så länge en telefon är ansluten eller webbsidan är öppen.
  Alltid på behövs för Cerbon. Första gången, när inga enheter är tillagda, är WiFi på i 30 minuter av sig själv.
- **Internet**: Välj → skärmen söker nätverk → tryck på ett → skriv lösenordet på skärmens tangentbord
  (123 för siffror och tecken, ↑ för en stor bokstav) → OK. Skärmen ansluter direkt, utan omstart.
- **Eget nät**: Spruce Hill Victron Bridge (före 1.5.0: Victron-Display), lösenord victron123, http://192.168.4.1. Där finns webbsidan, där man också kan lägga
  till enheter från skärmdumpar av VictronConnect, som i bryggan.
- **Internet** (1.6.1) visar läget först: "Ansluten · Marina · 10.20.31.44", "Ansluter till Marina …" eller
  "Av · använder Marina när WiFi är på". Förut stod nätets namn först även när WiFi var av, så det såg anslutet ut.
- **Uppdateringar** (raden heter så från 1.6.1, med versionen skärmen har): Sök letar online efter en ny version,
  Installera hämtar den. Skärmen startar om för båda och visar
  sedan WiFi-menyn med svaret. Svaret visar när det kollades ("Senaste versionen · kollat 3 h sedan"), eftersom
  skärmen bara letar vid start och när man trycker Sök: en version som kommit ut efteråt syns först efter nästa Sök.

## Koppla
CAN-kort (SN65HVD230) för NMEA 2000: **CTX till GPIO21, CRX till GPIO14**, 3V3 och GND.
GPIO21 och 14 sitter på kortets IO-kontakt (kontrollera på ditt kort). Andra pinnar kan väljas via webbens
API, men från 1.5.0 bara de som inget annat på kortet använder: GPIO 2, 6, 9, 14 och 21. Övriga sitter på skärmen,
pekskärmen, ljudet, SD-facket, lysdioden, USB, serieporten eller flash/PSRAM; en PSRAM-pinne skulle få skärmen att
krascha vid varje start. Sparade pinnar som inte är lediga (från en äldre version eller en säkerhetskopia) byts mot
21 och 14 vid start. NMEA 2000 slås på under Inställningar på skärmen (skärmen startar om).

Högtalaren sitter i kortets högtalarkontakt.

## Flasha
Första gången: öppna https://espressif.github.io/esptool-js/ i Chrome, anslut kortet, tryck Connect, skriv adressen
**0x0**, välj `victron-display-fnk0104s-full.bin` och tryck Program.

## Uppdatera (OTA)
Varje push till main bygger firmware på GitHub och lägger ut en release med numret i `firmware/src/fw_version.h`.
Höj numret för att skärmarna ska se en ny version.
- **Online**: på skärmen under WiFi → Version (se ovan), eller på webbsidan under Uppdatera skärmen. Skärmen
  måste vara ansluten till ett nät med internet. Den startar om för att leta (hämtningen behöver minnet som
  Bluetooth använder) och slår på WiFi igen efteråt, även om WiFi bara var påslaget en stund.
  Med WiFi **Alltid på** letar den efter en ny version vid varje start.
- **Från en fil**: samma ställe, Eller installera från en fil: `victron-display-fnk0104s-update.bin`. Fungerar
  utan internet, t.ex. från telefonen på skärmens eget nät.

## Felsöka
Kortets USB-port är också en seriell port (115200). Där skrivs start och krascher ut, och man kan skicka
`s` (status), `w` (WiFi på i 30 minuter), `x` (WiFi av), `n`/`o` (NMEA 2000 på/av, startar om), `d` (demoläge på/av),
`b` (ett pip), `t` (tider: hur länge skärmen ritar och skickar bilden, och längsta tiden för varje del av
programmets slinga; `T` nollställer dem också).

Under en uppdatering har skärmen en egen sida som rör sig hela tiden: en ring av prickar som snurrar, en
stapel och vad den gör (ansluter till WiFi, söker online, hämtar med procent, installerad). Den ritas av en egen
uppgift, så den står inte still medan servern är långsam att svara. Skärmen och webbsidan nämner inte GitHub,
bara "online".

Ett tryck syns direkt: knappen eller rutan blir mörkare inom sina runda hörn (ljusare i nattläget), en rad i
Inställningar får en ljus skugga, så länge fingret ligger kvar. Knappen gör sin sak när fingret lyfts. Drar man av fingret från knappen händer
inget.

Skärmen ritar hela bilden i minnet men skickar bara de delar som ändrats till panelen (en hel bild tar cirka
65 ms, en ny siffra några få). Sidor med levande värden ritas om två gånger i sekunden, övriga en gång.
När WiFi är av lyssnar Bluetooth hela tiden; med WiFi på delas radion.
`pio run -e fnk0104s_debug` bygger en version som skriver ut varje steg i starten.

## Bygga
    cd firmware && pio run              (firmware)
    sh test/run_tests.sh                 (avkodning, nycklar, skärmens och röstens logik)
    sh test/render_screens.sh            (alla sidor som bilder i test/out, ritade med skärmens egen kod)
    python3 tools/make_fonts.py          (typsnitt med åäö, från Inter)
    python3 tools/make_icons.py          (ikonerna och översiktens linjer, från designens SVG, med cairosvg)
    python3 tools/make_voice.py          (röstklippen, med Kokoro)

Buggletning (1.5.0): `sh test/fuzz.sh 60` matar avkodaren, skärmens modell, alla sidor (med slumpade enheter,
inställningar och tryck), säkerhetskopian, en historik full av skräp, versionerna och nyckelrättningen med
slumpade och trasiga värden en minut, med AddressSanitizer och UBSan (stoppar vid minsta läsning utanför ett
minne). Alla PC-tester går också att köra så. Hittade i 1.5.0: historiken kunde bli tom i upp till 5 minuter när
klockan ställdes tillbaka lite; en kortare lista medan den var nerskrollad visade en tom sida; en enhet borttagen på
webbsidan medan en annan enhets sida var öppen kunde få skärmen att glida till fel enhet (och ett andra tryck på Ta
bort radera den); CAN-pinnarna godtogs utan kontroll mot det kortet redan använder.

## Det här är inte kontrollerat
- Provat på FNK0104S: start, WiFi (accesspunkten, av och på flera gånger) och omstarter, via den seriella porten.
  Inte provat: vad skärmen visar, pekskärmen i liggande läge, skärmsläckaren, pulsen, TTG och vila/laddas, Bluetooth-enheter, NMEA 2000.
- Säkerhetskopian (1.2.0): filformatet och kontrollerna är testade på PC (test/test_backup.cpp) och sidorna är
  ritade, men SD-kortet är inte provat på kortet. Pinnarna kommer från Freenoves uppgifter för 2,8"-kortet
  (FNK0104B); 4,0"-kortet antas ha samma, som för skärmen, pekskärmen och ljudet.
- 1.1.0 (nya utseendet) är bara ritat på PC med skärmens egen kod (test/render_screens.sh), inte sett på panelen.
  Där kontrolleras också att prickarna på linjerna, som skickas ensamma 16 gånger i sekunden, ger samma bild som hela sidan.
- WiFi startar först som accesspunkt och med strömsparläget avstängt. Annars kraschade ESP32-S3:an
  (cache-fel när radion väcktes) direkt efter start.
- Högtalaren: pinnarna (MCLK 4, BCLK 5, WS 7, DOUT 8, förstärkare GPIO1 låg = på) och ljudkretsen ES8311 på
  adress 0x18 kommer från Freenoves exempel för 2,8"- och 4,0"-korten. Svarar inte kretsen står det "Inget ljud"
  under Inställningar.
- GPIO21 och 14 för CAN-kortet: tagna från 2,8"-kortets IO-kontakt.
- Felkoderna E-Bnn antas vara samma nummer som batteriet skickar. Larmens ordning (W/A-B01 till B09) följer bryggan.
- Provat på kortet: uppdatering från GitHub via WiFi-menyn (1.0.2 → 1.0.3). Uppdatering från fil på webbsidan är inte provad.
- 1.5.0 (teman, fabriksåterställning, namnet) är bara ritat och testat på PC. Röd natt är inte provad i mörker på
  panelen: hur rött den verkligen lyser beror på panelen. Raderingen av historikens flashminne vid
  fabriksåterställning är inte provad på kortet.
