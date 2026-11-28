# Pörssisähkö-paneeli – käyttöohje

Paneeli näyttää pörssisähkön hinnat ja kytkee enintään neljä Shelly-pistorasiaa Shelly Cloud -palvelun kautta. Pistorasia voi olla automaattisessa tilassa (AUTO), jolloin hinnan rajat ratkaisevat, tai käsitilassa (KÄSI), jolloin kytkee vain sinä.

Sivut alareunan välilehdissä: **Hinnat**, **Pistorasiat** ja **Asetukset**.

---

## 1. Ensimmäinen käyttöönotto

Uusi paneeli käynnistyy **asetustilaan**. Näytöllä näkyy verkon nimi `Porssi-Setup-XXXX` ja sen salasana (8 merkkiä).

1. **Liity puhelimella verkkoon.** Yhdistä puhelimen Wi-Fi verkkoon `Porssi-Setup-XXXX` ja anna salasana paneelin näytöltä. Asetussivu avautuu yleensä itsestään. Jos ei avaudu, avaa selaimessa osoite `http://192.168.4.1`.
2. **Wi-Fi.** Valitse kotiverkkosi Wi-Fi-listasta tai kirjoita verkon nimi. Anna salasana. Vain 2,4 GHz -verkot toimivat.
3. **Shelly Cloud.**
   - **Palvelin** näkyy Shelly-sovelluksessa samalla sivulla kuin valtuutusavain.
   - **Valtuutusavain:** avaa Shelly-sovellus, valitse **Käyttäjäasetukset** ja sieltä **Valtuutusavain pilveen**. Kopioi avain kokonaisena ja liitä se sivulle. Avain on pitkä merkkijono.
   - Jos avain on jo tallennettu, kenttä näyttää sen peitettynä. Jätä kenttä tyhjäksi, niin tallennettu avain säilyy. Jos vaihdat palvelimen, liitä myös avain uudelleen: tallennettua avainta käytetään vain tallennetun palvelimen kanssa.
4. **Pistorasiat.** Lisää jokainen pistorasia painikkeella **+ Lisää pistorasia** (enintään 4): anna nimi ja **laite-ID**.
   - Laite-ID löytyy Shelly-sovelluksesta: avaa laite, valitse **Asetukset** ja sieltä **Laitteen tiedot**.
   - Laite-ID on 6–23 merkkiä: kirjaimia, numeroita, `-` tai `_`.
5. **Testaa yhteys.** Sivu kokeilee Wi-Fi-yhteyden ja näyttää jokaiselle pistorasialle, löytyykö se, onko se verkossa ja mikä malli se on. Puhelin voi katketa hetkeksi, kun paneeli vaihtaa kanavaa. Yhdistä puhelin silloin uudelleen paneelin verkkoon `Porssi-Setup-XXXX`.
6. **Tallenna ja käynnistä uudelleen.** Paneeli käynnistyy uudelleen noin 1,5 sekunnin kuluttua. Se yhdistää Wi-Fi-verkkoon, hakee kellonajan ja hinnat sekä alkaa ohjata pistorasioita.

Jos Testaa yhteys ilmoittaa virheen, korjaa kenttä ja kokeile uudelleen. Virheviestit ovat vianetsintäkohdassa (luku 10).

---

## 2. Sivut

### Hinnat

- Suuri nykyinen hinta (c/kWh, sisältää arvonlisäveron).
- Tuntipalkit tänään ja huomenna. Huomisen hinnat tulevat yleensä noin klo 14 jälkeen.
- Napauta palkkia, niin näet sen hinnan hetken ajan.
- **Suunnitelmapalkki** kertoo 15 minuutin jaksoittain, milloin pistorasia on päällä ja milloin pois, ja näyttää seuraavan kytkennän (esim. "Seuraava: ...").
- Suunnitelma himmenee, jos pistorasian tila ei ole tiedossa.

### Pistorasiat

- Yksi kortti jokaiselle pistorasialle: nimi, tila (PÄÄLLÄ / POIS), teho (W) ja malli.
- Kortin tilaa näkyy myös tila AUTO tai KÄSI.
- **KÄYNNISTÄ** tai **SAMMUTA** kytkee pistorasian heti. Painike harmaantuu, kun komento on kesken.
- AUTO-tilassa napin painallus on tilapäinen ohitus, ks. luku 4.

### Asetukset

- **Valitse pistorasia** yläreunan valitsimesta.
- **Ohjaustila:** AUTO tai KÄSI.
- **Päälle kun hinta ≤** ja **Pois kun hinta ≥:** rajat c/kWh. Käytettävissä olevat arvot ovat välillä -50 ja 200.
- Painikkeet **Peruuta** ja **Tallenna**. Tallenna soveltaa muutokset heti. Jos tallennat ilman, että mitään muutetaan, AUTO-tilan käsiohjaus säilyy.
- **Verkko ja Shelly -kortti** näyttää Wi-Fi-yhteyden ja IP-osoitteen, Shelly Cloud -tilan, pistorasioiden määrän ja Yötilan.
- Kortissa on painikkeet **Näyttö** (Yötila), **Asetussivu** ja **Asetustila (oma Wi-Fi)**.

---

## 3. Automaattitila (AUTO)

Jokaisella pistorasialla on kaksi rajaa:

- **Päälle kun hinta ≤** (ala-raja): kun hinta on rajan tasolla tai sen alla, pistorasia kytketään päälle.
- **Pois kun hinta ≥** (yläraja): kun hinta on rajan tasolla tai sen yläpuolella, pistorasia kytketään pois.
- Kun hinta on rajojen välissä, pistorasia pysyy siinä tilassa, jossa se on.

Esimerkki: raja päälle 10 c, raja pois 20 c.
- Hinta on 15 c ja pistorasia on pois. Hinta laskee 10 c:een: pistorasia kytkeytyy päälle.
- Hinta nousee 15 c:een: pistorasia pysyy päällä.
- Hinta nousee 20 c:een: pistorasia kytkeytyy pois.

Paneeli kytkee pistorasian vain silloin, kun hinta saavuttaa toisen rajan, ei joka kerta, kun se tarkistaa hinnan.

### Käsin kytkeminen AUTO-tilassa

Jos kytket pistorasian painikkeesta AUTO-tilassa, kytkentä pitää siihen asti, kunnes hinta ylittää seuraavan rajan. Pistorasiakortissa näkyy teksti **Käsiohjaus voimassa seuraavaan rajaan**.

Esimerkki: pistorasia on pois, ja hinta on rajojen välissä. Kytket sen päälle käsin. Se pysyy päällä, kunnes hinta nousee yläraja-arvoon (pois).

Kun muutat rajoja tai tilaa, paneeli soveltaa nykyisen hinnan heti. Jos hinta on rajojen välissä, mitään ei tapahdu, ennen kuin hinta ylittää rajan.

---

## 4. Käsitila (KÄSI)

- Pistorasia kytkeytyy vain, kun painat **KÄYNNISTÄ** tai **SAMMUTA**.
- Paneeli ei kytke pistorasiaa hinnan perusteella.
- Vaihda tila Asetukset-sivun **Ohjaustila**-valinnalla.

---

## 5. Suunnitelmapalkki

Suunnitelmapalkki näyttää, miten pistorasia kytkeytyy seuraavan vuorokauden aikana AUTO-tilassa ja nykyisillä rajoilla. Palkin alla oleva teksti kertoo seuraavan kytkennän ajan ja hinnan sekä päälläoloajan seuraavan 24 tunnin aikana ja sen keskihinnan (esimerkiksi "4,75 h päällä seuraavan 24 h aikana").

Suunnitelma perustuu paneelilla oleviin hintoihin. Jos hinnat loppuvat kesken 24 tunnin, yhteenvetoon tulee merkintä siitä. Suunnitelma olettaa, että jokainen kytkentä onnistuu.

---

## 6. Yötila

Yötila sammuttaa näytön taustavalon ajastetusti, esimerkiksi yöllä.

**Asetukset → Näyttö** avaa asetukset:

- **Yötila PÄÄLLÄ / POIS.** Oletus on POIS.
- **Näyttö sammuu** ja **Näyttö syttyy:** kellonajat 15 minuutin välein. Oletus on 22:00 ja 07:00.
- Paina **Tallenna**. Paneeli vahvistaa tallennuksen. Kun Yötila on POIS, kellonajat eivät ole käytössä.

Miten Yötila toimii:

- Ikkunan aikana näyttö sammuu minuutin kuluttua viimeisestä kosketuksesta.
- Pimeästä näytöstä **ensimmäinen kosketus vain herättää näytön**. Se ei paina mitään painiketta.
- Muut kosketukset toimivat normaalisti.
- Ohjaus jatkuu yöllä: pistorasiat kytkeytyvät, hinnat päivittyvät ja Shelly-tila seurataan.
- Ennen kuin kellonaika on asetettu, näyttö pysyy päällä.
- Kun ikkuna päättyy, näyttö syttyy heti.

---

## 7. Asetussivun avaaminen myöhemmin

Asetussivulle pääsee myös, kun paneeli on normaalitilassa (ei asetustilassa):

1. Avaa **Asetukset → Asetussivu**. Paneeli näyttää osoitteen (`http://` ja paneelin IP-osoite), 6-numeroisen **PIN-koodin** ja QR-koodin. PIN on voimassa **10 minuuttia**.
2. Avaa osoite puhelimella tai tietokoneella samassa verkossa.
3. Anna PIN. Viisi väärää PIN-koodia lukitsevat sivun. Avaa silloin Asetussivu uudelleen paneelilta.
4. Kun olet valmis, paina **Sulje**. PIN-koodi raukeaa heti.

Asetussivu käyttää lähiverkossa salaamatonta HTTP-yhteyttä (ei HTTPS). Avaa se siksi vain luotetussa verkossa, esimerkiksi omassa kotiverkossasi, älä vierasverkossa tai julkisessa verkossa.

Tallenna muutokset painikkeella **Tallenna ja käynnistä uudelleen**, kuten ensimmäisessä käyttöönotossa. Paneeli käynnistyy uudelleen.

---

## 8. Asetustila Asetukset-sivulta

Asetustila on tarkoitettu uuden Wi-Fi-verkon asettamiseen, esimerkiksi kun kotiverkko vaihtuu.

1. Paina **Asetukset → Asetustila (oma Wi-Fi)**.
2. Vahvista kysymyksessä **Siirry asetustilaan?** Paneeli käynnistyy uudelleen asetustilaan.
3. Liity puhelimella verkkoon `Porssi-Setup-XXXX` ja tee asetukset kuten luvussa 1.
4. Peruuta-painikkeella tai tallennuksella paneeli käynnistyy uudelleen normaalitilaan.

Asetustila käynnistyy **vain** ensimmäisellä käynnistyksellä tai tästä painikkeesta. Paneeli ei siirry asetustilaan itse, vaikka Wi-Fi katkeaisi.

---

## 9. Jos Wi-Fi katkeaa

- Paneeli näyttää viimeisimmät hinnat. Pistorasiakorteissa lukee **EI YHTEYTTÄ** ja **Ei Wi-Fi-yhteyttä**, koska pistorasioiden tilaa ei silloin tiedetä. Pistorasiat pysyvät siinä tilassa, jossa ne olivat.
- Paneeli yrittää yhdistää uudelleen itse. Yrityksen väli kasvaa, enintään 30 sekuntiin.
- Kun verkko palaa, paneeli yhdistää, päivittää hinnat ja jatkaa ohjausta.
- Pistorasioita ei voi kytkeä, ennen kuin yhteys palaa, koska kytkentä kulkee Shelly Cloud -palvelun kautta.
- Jos verkon nimi tai salasana on vaihtunut, paneeli ei löydä verkkoa itse. Käytä silloin luvun 8 asetustilaa.

---

## 10. Vianetsintä

| Mitä näet | Mitä se tarkoittaa ja mitä teet |
|---|---|
| **Shelly: väärä avain (UNAUTHORIZED)** tai **Valtuutusavain hylättiin** | Avain on väärä tai vanhentunut. Kopioi uusi valtuutusavain Shelly-sovelluksesta (Käyttäjäasetukset → Valtuutusavain pilveen) ja liitä se Asetussivulle. |
| **Shelly: ei verkkoyhteyttä** tai **EI YHTEYTTÄ** | Paneeli ei saa yhteyttä Shelly Cloud -palveluun. Tarkista paneelin Wi-Fi ja internetyhteys. Asetukset-kortissa näkyy Wi-Fi-tila. |
| **Kytkentä: laite ei ole verkossa** | Pistorasia ei vastaa. Tarkista, että se on virrassa ja Wi-Fi-yhteydessä. Kun pistorasia palaa verkkoon, paneeli näyttää sen tilan uudelleen. |
| **Laitetta ei löydy Shelly-tililtä** | Laite-ID on väärin tai pistorasia on toisella Shelly-tilillä. Tarkista laite-ID Shelly-sovelluksesta (laite → Asetukset → Laitteen tiedot). |
| **Haetaan hintoja…** pitkään, tai hinnat eivät päivity | Hintoja ei saada. Tarkista Wi-Fi ja internetyhteys. Paneeli yrittää uudelleen itse (noin tunnin välein, lyhyemmin virheen jälkeen). |
| **Haetaan aikaa…** tai **Aika ei tiedossa** | Kellonaikaa ei ole vielä asetettu. Paneeli hakee sen verkkoaikapalvelusta, kun yhteys on. Jos verkkoaikapalvelu ei vastaa, paneeli ottaa ajan hintapalvelun vastauksesta. Ohjaus ei tee mitään ennen kuin kellonaika on tiedossa. |
| **AUTO keskeytetty: ei kelloa** tai **AUTO keskeytetty: ei hintaa** | Kellonaikaa tai tämän hetken hintaa ei ole, joten AUTO-ohjaus ei kytke mitään. Pistorasia pysyy siinä tilassa, jossa se on. Ohjaus jatkuu itse, kun aika ja hinta ovat taas tiedossa. Tarkista internetyhteys. |
| **Ei Wi-Fi-yhteyttä** | Paneelin Wi-Fi-yhteys on katki (luku 9). Paneeli yhdistää itse uudelleen. |
| **Kytkentä epäonnistui (…)** | Kytkentä ei onnistunut. Kokeile uudelleen. Jos viesti toistuu, tarkista Shelly-avain ja laitteen verkkoyhteys. |
| **Käsiohjaus voimassa seuraavaan rajaan** | Ei virhe. Pistorasia on kytketty käsin AUTO-tilassa ja pysyy siinä seuraavaan rajan ylitykseen asti (luku 3). |
| Näyttö on pimeä | Yötila on päällä ja aika on ikkunassa. Kosketa näyttöä. Tarkista asetukset kohdasta Asetukset → Näyttö. |
| Asetussivun PIN ei käy | PIN on vanhentunut (10 min) tai sivu on lukittu viidestä väärästä PIN-koodista. Avaa Asetussivu paneelilta uudelleen. |

Jos ongelma jatkuu, ota yhteyttä ylläpitäjään ja kerro, mitä näytöllä lukee.
