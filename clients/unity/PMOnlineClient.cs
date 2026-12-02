// Port addition (not in the original game): client for the Pocket Mortys RE Online backend
// (Cloudflare Worker + D1, repo molnarnoah/Pocket-Mortys-RE-Online). Coroutine based, UnityWebRequest only.
// The login token is kept in PlayerPrefs so the player stays signed in between sessions.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Text;
using UnityEngine;
using UnityEngine.Networking;

public static class PMOnlineClient
{
	public const string DefaultBaseUrl = "https://pocket-mortys-re-online-api.molnarnoahh.workers.dev";

	private const string kTokenKey = "PMOnline.Token";
	private const string kUrlKey = "PMOnline.BaseUrl";
	private const string kUserKey = "PMOnline.Username";

	public static string BaseUrl
	{
		get { string u = PlayerPrefs.GetString(kUrlKey, ""); return string.IsNullOrEmpty(u) ? DefaultBaseUrl : u.TrimEnd('/'); }
		set { PlayerPrefs.SetString(kUrlKey, value ?? ""); PlayerPrefs.Save(); }
	}

	public static string Token
	{
		get { return PlayerPrefs.GetString(kTokenKey, ""); }
		private set { PlayerPrefs.SetString(kTokenKey, value ?? ""); PlayerPrefs.Save(); }
	}

	public static string LastUsername
	{
		get { return PlayerPrefs.GetString(kUserKey, ""); }
		private set { PlayerPrefs.SetString(kUserKey, value ?? ""); PlayerPrefs.Save(); }
	}

	public static bool IsLoggedIn => !string.IsNullOrEmpty(Token);

	// ---- response types (JsonUtility: public fields, [Serializable]) ----

	[Serializable]
	public class Response
	{
		public bool ok;
		public string error;
		public string message;
		[NonSerialized] public long httpStatus;
		[NonSerialized] public string raw;

		public string ErrorText()
		{
			if (!string.IsNullOrEmpty(message)) return message;
			if (!string.IsNullOrEmpty(error)) return error;
			return httpStatus == 0 ? "Can't reach the server." : "Server error (" + httpStatus + ").";
		}
	}

	[Serializable]
	public class UserInfo
	{
		public string id;
		public string username;
		public string avatarId;
		public int coins;
		public int coupons;
		public int rating;
		public int wins;
		public int losses;
	}

	// Mortys are uploaded with data = { json: JsonUtility.ToJson(MortyData) } so they come back intact.
	[Serializable] public class MortyBlob { public string json; }

	[Serializable]
	public class OnlineMorty
	{
		public string id;
		public string mortyId;
		public int level;
		public int xp;
		public bool locked;
		public MortyBlob data;
	}

	[Serializable] public class Deck { public int slot; public List<string> mortyIds; public bool active; }

	[Serializable] public class AuthResponse : Response { public string token; public UserInfo user; }

	[Serializable] public class StateResponse : Response { public long serverTime; public UserInfo user; public List<OnlineMorty> ownedMortys; public List<Deck> decks; }

	[Serializable] public class UploadResponse : Response { public List<string> ids; }

	[Serializable] public class EnergyResponse : Response { public int energy; public int max; public int nextPointInSeconds; }

	[Serializable] public class Opponent { public string id; public string username; public string avatarId; public int rating; }

	[Serializable] public class MatchResponse : Response { public string matchId; public bool isBot; public Opponent opponent; public List<OnlineMorty> opponentDeck; public int energyLeft; }

	[Serializable] public class ReportResponse : Response { public int ratingDelta; public int rating; }

	[Serializable] public class ScoreEntry { public int rank; public string username; public string avatarId; public int rating; public int wins; public int losses; }

	[Serializable] public class ScoreMe { public int rank; public int rating; }

	[Serializable] public class ScoresResponse : Response { public List<ScoreEntry> entries; public ScoreMe me; }

	[Serializable] public class ClaimResponse : Response { public int coins; public int coupons; }

	[Serializable] public class OfferWants { public string mortyId; public int minLevel; }

	[Serializable] public class Offer { public string id; public string seller; public string status; public long createdAt; public OnlineMorty offered; public OfferWants wants; }

	[Serializable] public class OffersResponse : Response { public List<Offer> offers; }

	[Serializable] public class OfferCreatedResponse : Response { public string offerId; }

	[Serializable] public class TradeDoneResponse : Response { public string received; public string gave; }

	[Serializable] public class Raid { public string id; public string bossMortyId; public int bossLevel; public int hp; public int maxHp; public long startsAt; public long endsAt; public bool defeated; }

	[Serializable] public class RaidMe { public int damage; public int attempts; public int claimed; }

	[Serializable] public class RaidResponse : Response { public Raid raid; public RaidMe me; public long serverTime; }

	// ---- request bodies ----

	[Serializable] private class Credentials { public string username; public string password; public string platform = "windows"; }
	[Serializable] public class UploadMorty { public string mortyId; public int level; public int xp; public MortyBlob data; }
	[Serializable] private class UploadBody { public List<UploadMorty> mortys; }
	[Serializable] private class UpdateBody { public string id; public int level; public int xp; public MortyBlob data; }
	[Serializable] private class DeckBody { public int slot; public List<string> mortyIds; public bool active; }
	[Serializable] private class ReportBody { public string matchId; public string result; }
	[Serializable] private class CreateOfferBody { public string ownedMortyId; public string wantedMortyId; public int minLevel; }
	[Serializable] private class AcceptOfferBody { public string offerId; public string ownedMortyId; }
	[Serializable] private class OfferIdBody { public string offerId; }

	// ---- transport ----

	public static IEnumerator Send<T>(string method, string path, object body, Action<T> done) where T : Response, new()
	{
		using (UnityWebRequest req = new UnityWebRequest(BaseUrl + path, method))
		{
			if (body != null)
			{
				string json = body as string ?? JsonUtility.ToJson(body);
				req.uploadHandler = new UploadHandlerRaw(Encoding.UTF8.GetBytes(json));
				req.SetRequestHeader("Content-Type", "application/json");
			}
			req.downloadHandler = new DownloadHandlerBuffer();
			req.timeout = 20;
			if (IsLoggedIn) req.SetRequestHeader("Authorization", "Bearer " + Token);
			yield return req.SendWebRequest();

			T res = null;
			string text = req.downloadHandler != null ? req.downloadHandler.text : null;
			if (!string.IsNullOrEmpty(text) && text.TrimStart().StartsWith("{"))
			{
				try { res = JsonUtility.FromJson<T>(text); } catch (Exception e) { Debug.LogWarning("[Online] bad JSON from " + path + ": " + e.Message); }
			}
			if (res == null) res = new T { ok = false, error = "network" };
			res.httpStatus = req.responseCode;
			res.raw = text;
			// A token the server no longer accepts is dropped so the login screen comes back.
			if (req.responseCode == 401 && path != "/user/login") Token = "";
			if (!res.ok) Debug.Log("[Online] " + method + " " + path + " -> " + req.responseCode + " " + res.ErrorText());
			done?.Invoke(res);
		}
	}

	public static IEnumerator Post<T>(string path, object body, Action<T> done) where T : Response, new() => Send("POST", path, body ?? "{}", done);

	public static IEnumerator Get<T>(string path, Action<T> done) where T : Response, new() => Send<T>("GET", path, null, done);

	// ---- accounts ----

	public static IEnumerator Register(string username, string password, Action<AuthResponse> done) =>
		Post<AuthResponse>("/user/register", new Credentials { username = username, password = password }, r => { Remember(r, username); done?.Invoke(r); });

	public static IEnumerator Login(string username, string password, Action<AuthResponse> done) =>
		Post<AuthResponse>("/user/login", new Credentials { username = username, password = password }, r => { Remember(r, username); done?.Invoke(r); });

	private static void Remember(AuthResponse r, string username)
	{
		if (r == null || !r.ok || string.IsNullOrEmpty(r.token)) return;
		Token = r.token;
		LastUsername = username;
	}

	public static IEnumerator Logout()
	{
		yield return Post<Response>("/user/logout", null, null);
		Token = "";
	}

	public static IEnumerator Health(Action<Response> done) => Get("/health", done);

	[Serializable] private class PasswordBody { public string password; }

	// Deletes the account on the server and forgets the token here.
	public static IEnumerator DeleteAccount(string password, Action<Response> done) =>
		Post<Response>("/user/delete", new PasswordBody { password = password }, r => { if (r.ok) Token = ""; done?.Invoke(r); });

	// ---- session ----

	public static IEnumerator State(Action<StateResponse> done) => Get("/session/state", done);

	public static IEnumerator Upload(List<UploadMorty> mortys, Action<UploadResponse> done) =>
		Post("/session/owned_morties/upload", new UploadBody { mortys = mortys }, done);

	public static IEnumerator UpdateMorty(string onlineId, UploadMorty m, Action<Response> done) =>
		Post("/session/owned_morties/update", new UpdateBody { id = onlineId, level = m.level, xp = m.xp, data = m.data }, done);

	public static IEnumerator EditDeck(int slot, List<string> onlineIds, bool active, Action<Response> done) =>
		Post("/session/deck/edit", new DeckBody { slot = slot, mortyIds = onlineIds, active = active }, done);

	// ---- arena ----

	public static IEnumerator Energy(Action<EnergyResponse> done) => Get("/arena/energy/fetch", done);

	public static IEnumerator FindMatch(Action<MatchResponse> done) => Post("/arena/battle/find", null, done);

	public static IEnumerator Report(string matchId, bool won, Action<ReportResponse> done) =>
		Post("/arena/battle/report", new ReportBody { matchId = matchId, result = won ? "win" : "loss" }, done);

	public static IEnumerator Scores(Action<ScoresResponse> done) => Get("/arena/scores/list?limit=50", done);

	public static IEnumerator ClaimArenaRewards(Action<ClaimResponse> done) => Post("/arena/rewards/claim", null, done);

	// ---- trading ----

	public static IEnumerator Offers(Action<OffersResponse> done) => Get("/trading/offer/list", done);

	public static IEnumerator MyOffers(Action<OffersResponse> done) => Get("/trading/offer/mine", done);

	public static IEnumerator CreateOffer(string ownedMortyId, string wantedMortyId, int minLevel, Action<OfferCreatedResponse> done) =>
		Post("/trading/offer/create", new CreateOfferBody { ownedMortyId = ownedMortyId, wantedMortyId = wantedMortyId, minLevel = Mathf.Max(1, minLevel) }, done);

	public static IEnumerator AcceptOffer(string offerId, string ownedMortyId, Action<TradeDoneResponse> done) =>
		Post("/trading/offer/accept", new AcceptOfferBody { offerId = offerId, ownedMortyId = ownedMortyId }, done);

	public static IEnumerator CancelOffer(string offerId, Action<Response> done) =>
		Post("/trading/offer/cancel", new OfferIdBody { offerId = offerId }, done);

	// ---- raids ----

	public static IEnumerator CurrentRaid(Action<RaidResponse> done) => Get("/raid/current", done);

	// ---- MortyData <-> online Morty ----

	public static UploadMorty ToUpload(MortyData m)
	{
		return new UploadMorty { mortyId = m.id, level = m.level, xp = m.xp, data = new MortyBlob { json = JsonUtility.ToJson(m) } };
	}

	// Rebuilds a battle-ready copy. Unknown ids (e.g. bot decks naming Mortys this build lacks) become a random
	// Morty of the same level so a match never fails to start.
	public static MortyData ToMortyData(OnlineMorty o)
	{
		if (o == null) return null;
		int level = Mathf.Clamp(o.level, 1, 100);
		MortyData m = string.IsNullOrEmpty(o.mortyId) ? null : MortyDefs.GetNewMortyData(o.mortyId, level, eIVSetUp.RANDOM, eEVSetUp.RANDOM);
		if (m == null)
		{
			MortyIDListParams p = new MortyIDListParams();
			m = MortyDefs.GetNewRandomMortyData(level, eIVSetUp.RANDOM, eEVSetUp.RANDOM, p, true);
			if (m == null) return null;
		}
		else if (o.data != null && !string.IsNullOrEmpty(o.data.json))
		{
			try
			{
				JsonUtility.FromJsonOverwrite(o.data.json, m);
				if (m.id != o.mortyId || MortyDefs.GetNewMortyData(m.id, 1, eIVSetUp.NONE, eEVSetUp.NONE) == null) m.id = o.mortyId;
				m.SetLevel(Mathf.Clamp(m.level, 1, 100));
			}
			catch (Exception e)
			{
				Debug.LogWarning("[Online] couldn't read Morty data for " + o.mortyId + ": " + e.Message);
			}
		}
		m.SetGuid(Guid.NewGuid().ToString());
		m.ResetBattleModifiers();
		m.ResetAilments();
		m.ReviveFull();
		m.RestoreAllPPFull();
		return m;
	}
}
