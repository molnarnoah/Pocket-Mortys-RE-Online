// Pocket Mortys RE Online - Unity client for the Windows port (Unity 2022.3).
// Drop into Assets/Scripts and call from coroutines, e.g.:
//   yield return PMOnlineClient.Login("rick_c137", "password", r => Debug.Log(r.ok));
// The bearer token is kept in PlayerPrefs ("pmo_token"); the server URL in PlayerPrefs ("pmo_base_url").
using System;
using System.Collections;
using System.Text;
using UnityEngine;
using UnityEngine.Networking;

public static class PMOnlineClient
{
	public const string DefaultBaseUrl = "https://pocket-mortys-re-online-api.YOUR-SUBDOMAIN.workers.dev";

	public static string BaseUrl
	{
		get => PlayerPrefs.GetString("pmo_base_url", DefaultBaseUrl);
		set { PlayerPrefs.SetString("pmo_base_url", value); PlayerPrefs.Save(); }
	}

	public static string Token
	{
		get => PlayerPrefs.GetString("pmo_token", "");
		private set { PlayerPrefs.SetString("pmo_token", value ?? ""); PlayerPrefs.Save(); }
	}

	public static bool IsLoggedIn => !string.IsNullOrEmpty(Token);

	[Serializable]
	public class Response
	{
		public bool ok;
		public string error;
		public string message;
		public long httpStatus;
		[NonSerialized] public string raw;
	}

	[Serializable] public class AuthResponse : Response { public string token; public UserInfo user; }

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

	[Serializable] class Credentials { public string username; public string password; public string platform = "windows"; }

	// ---- low level ----

	public static IEnumerator Send<T>(string method, string path, object body, Action<T> done) where T : Response, new()
	{
		using (UnityWebRequest req = new UnityWebRequest(BaseUrl.TrimEnd('/') + path, method))
		{
			if (body != null)
			{
				req.uploadHandler = new UploadHandlerRaw(Encoding.UTF8.GetBytes(body as string ?? JsonUtility.ToJson(body)));
				req.SetRequestHeader("Content-Type", "application/json");
			}
			req.downloadHandler = new DownloadHandlerBuffer();
			if (IsLoggedIn) req.SetRequestHeader("Authorization", "Bearer " + Token);
			req.timeout = 15;
			yield return req.SendWebRequest();
			T result;
			string text = req.downloadHandler != null ? req.downloadHandler.text : null;
			try { result = string.IsNullOrEmpty(text) ? new T() : JsonUtility.FromJson<T>(text); }
			catch { result = new T(); }
			if (result == null) result = new T();
			result.raw = text;
			result.httpStatus = req.responseCode;
			if (req.result == UnityWebRequest.Result.ConnectionError) { result.ok = false; result.error = "offline"; result.message = req.error; }
			if (result.httpStatus == 401) Token = "";
			done?.Invoke(result);
		}
	}

	public static IEnumerator Post<T>(string path, object body, Action<T> done) where T : Response, new() => Send("POST", path, body ?? "{}", done);

	public static IEnumerator Get<T>(string path, Action<T> done) where T : Response, new() => Send<T>("GET", path, null, done);

	// ---- accounts ----

	public static IEnumerator Register(string username, string password, Action<AuthResponse> done)
	{
		return Post<AuthResponse>("/user/register", new Credentials { username = username, password = password }, r =>
		{
			if (r.ok) Token = r.token;
			done?.Invoke(r);
		});
	}

	public static IEnumerator Login(string username, string password, Action<AuthResponse> done)
	{
		return Post<AuthResponse>("/user/login", new Credentials { username = username, password = password }, r =>
		{
			if (r.ok) Token = r.token;
			done?.Invoke(r);
		});
	}

	public static void Logout()
	{
		Token = "";
	}

	// ---- typed shortcuts (JSON bodies are small, so they are written by hand) ----

	public static IEnumerator FindArenaMatch(Action<Response> done) => Post("/arena/battle/find", null, done);

	public static IEnumerator ReportArenaMatch(string matchId, bool won, Action<Response> done) =>
		Post("/arena/battle/report", "{\"matchId\":\"" + matchId + "\",\"result\":\"" + (won ? "win" : "loss") + "\"}", done);

	public static IEnumerator ArenaScores(Action<Response> done) => Get("/arena/scores/list", done);

	public static IEnumerator SessionState(Action<Response> done) => Get("/session/state", done);

	public static IEnumerator Health(Action<Response> done) => Get("/health", done);
}
