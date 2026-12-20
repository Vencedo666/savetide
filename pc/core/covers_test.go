package core

import "testing"

func TestCoverNames(t *testing.T) {
	for in, want := range map[string]string{
		"Chrono Trigger (USA) (Rev 1)": "Chrono Trigger", "Snes9x/Legend of Zelda, The - A Link to the Past (USA)": "The Legend of Zelda - A Link to the Past",
		"GOD OF WAR®: GHOST OF SPARTA™": "GOD OF WAR: GHOST OF SPARTA", "Crash Bandicoot (USA)_1": "Crash Bandicoot", "Mcd001": "", "ULUS10041": "", "SCUS-94163": "", "shared_card_1": "", "tudo": "", "Pokemon - Emerald [!]": "Pokemon - Emerald",
	} {
		if g := CoverQuery(in); g != want {
			t.Errorf("%q: %q", in, g)
		}
	}
	gs := []SGDBGame{{1, "God of War II"}, {2, "God of War: Ghost of Sparta"}, {3, "God of War"}, {4, "Pokémon Emerald Version"}, {5, "Final Fantasy VII"}}
	for q, want := range map[string]int64{"GOD OF WAR": 3, "God of War 2": 1, "GOD OF WAR GHOST OF SPARTA": 2, "God of War III": 0, "Pokemon - Emerald": 4, "Final Fantasy 7": 5, "Final Fantasy": 0, "Tekken 6": 0} {
		if g, ok := BestGame(q, gs); ok != (want != 0) || ok && g.ID != want {
			t.Errorf("%q: %v %v", q, g, ok)
		}
	}
	for _, u := range []string{"http://cdn2.steamgriddb.com/a", "https://evil.com/steamgriddb.com", "https://steamgriddb.com.evil.com/x", "file:///etc/passwd", "https://s3.amazonaws.com/outro/x"} {
		if sgdbHost(u) {
			t.Error("aceitou", u)
		}
	}
}

func TestClientJSON(t *testing.T) {
	for _, s := range []string{`{"installed":{"client_id":"a","client_secret":"b","redirect_uris":[]}}`, `{"client_id":"a","client_secret":"b"}`} {
		if i, k := ClientFromJSON([]byte(s)); i != "a" || k != "b" {
			t.Error(s, i, k)
		}
	}
}
