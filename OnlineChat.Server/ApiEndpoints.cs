using System.IdentityModel.Tokens.Jwt;
using System.Security.Claims;
using System.Text;
using Microsoft.AspNetCore.Identity;
using Microsoft.AspNetCore.SignalR;
using Microsoft.EntityFrameworkCore;
using Microsoft.IdentityModel.Tokens;
using Npgsql;

namespace OnlineChat.Server;

public static class ApiEndpoints
{
    public static IEndpointRouteBuilder MapChatApi(this IEndpointRouteBuilder endpoints)
    {
        var auth = endpoints.MapGroup("/api/auth");
        auth.MapPost("/register", RegisterAsync);
        auth.MapPost("/login", LoginAsync);

        var users = endpoints.MapGroup("/api/users").RequireAuthorization();
        users.MapGet("/me", GetProfileAsync);
        users.MapPut("/me", UpdateProfileAsync);
        users.MapPut("/me/password", ChangePasswordAsync);
        users.MapGet("/search", SearchUsersAsync);

        var conversations = endpoints.MapGroup("/api/conversations").RequireAuthorization();
        conversations.MapGet("/", GetConversationsAsync);
        conversations.MapPost("/", CreateConversationAsync);
        conversations.MapGet("/{conversationId:guid}/messages", GetMessagesAsync);
        conversations.MapPost("/{conversationId:guid}/messages", SendMessageAsync);

        return endpoints;
    }

    private static async Task<IResult> RegisterAsync(
        RegisterRequest request,
        UserManager<ChatUser> userManager,
        AppDbContext db,
        IConfiguration configuration)
    {
        if (string.IsNullOrWhiteSpace(request.Email) ||
            string.IsNullOrWhiteSpace(request.Username) ||
            string.IsNullOrWhiteSpace(request.DisplayName) ||
            string.IsNullOrWhiteSpace(request.Password))
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["request"] = ["Email, username, nama, dan password wajib diisi."]
            });
        }

        var email = request.Email.Trim();
        var username = request.Username.Trim().ToLowerInvariant();
        var displayName = request.DisplayName.Trim();
        if (email.Length is < 3 or > 256 || !email.Contains('@') ||
            username.Length is < 3 or > 32 || !username.All(IsUsernameCharacter) ||
            displayName.Length is < 1 or > 80)
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["request"] = ["Email, username, nama, atau password tidak valid."]
            });
        }

        if (await userManager.FindByEmailAsync(email) is not null ||
            await db.Users.AnyAsync(existing => existing.Username == username))
        {
            return Results.Conflict(new { error = "Email atau username sudah digunakan." });
        }

        var user = new ChatUser
        {
            Email = email,
            UserName = email,
            Username = username,
            DisplayName = displayName,
            LockoutEnabled = true
        };
        IdentityResult result;
        try
        {
            result = await userManager.CreateAsync(user, request.Password);
        }
        catch (DbUpdateException exception) when (IsUniqueConstraintViolation(exception))
        {
            return Results.Conflict(new { error = "Email atau username sudah digunakan." });
        }

        if (!result.Succeeded)
        {
            return Results.ValidationProblem(result.Errors
                .GroupBy(error => error.Code)
                .ToDictionary(group => group.Key, group => group.Select(error => error.Description).ToArray()));
        }

        return Results.Ok(new AuthResponse(CreateToken(user, configuration), ToProfile(user)));
    }

    private static async Task<IResult> LoginAsync(
        LoginRequest request,
        UserManager<ChatUser> userManager,
        IConfiguration configuration)
    {
        if (string.IsNullOrWhiteSpace(request.Email) || string.IsNullOrWhiteSpace(request.Password))
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["request"] = ["Email dan password wajib diisi."]
            });
        }

        var email = request.Email.Trim();
        var user = await userManager.FindByEmailAsync(email);
        if (user is null || await userManager.IsLockedOutAsync(user))
        {
            return Results.Problem("Email atau password salah.", statusCode: StatusCodes.Status401Unauthorized);
        }

        if (!await userManager.CheckPasswordAsync(user, request.Password))
        {
            await userManager.AccessFailedAsync(user);
            return Results.Problem("Email atau password salah.", statusCode: StatusCodes.Status401Unauthorized);
        }

        await userManager.ResetAccessFailedCountAsync(user);
        return Results.Ok(new AuthResponse(CreateToken(user, configuration), ToProfile(user)));
    }

    private static async Task<IResult> GetProfileAsync(ClaimsPrincipal principal, UserManager<ChatUser> userManager)
    {
        var user = await GetCurrentUserAsync(principal, userManager);
        return user is null ? Results.Unauthorized() : Results.Ok(ToProfile(user));
    }

    private static async Task<IResult> UpdateProfileAsync(
        UpdateProfileRequest request,
        ClaimsPrincipal principal,
        UserManager<ChatUser> userManager,
        AppDbContext db)
    {
        var user = await GetCurrentUserAsync(principal, userManager);
        if (user is null)
        {
            return Results.Unauthorized();
        }

        if (string.IsNullOrWhiteSpace(request.Username) || string.IsNullOrWhiteSpace(request.DisplayName))
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["profile"] = ["Nama dan username wajib diisi."]
            });
        }

        var username = request.Username.Trim().ToLowerInvariant();
        var displayName = request.DisplayName.Trim();
        if (username.Length is < 3 or > 32 || !username.All(IsUsernameCharacter) ||
            displayName.Length is < 1 or > 80)
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["profile"] = ["Username harus 3-32 karakter (huruf, angka, titik, atau garis bawah) dan nama 1-80 karakter."]
            });
        }

        if (await db.Users.AnyAsync(other => other.Id != user.Id && other.Username == username))
        {
            return Results.Conflict(new { error = "Username sudah digunakan." });
        }

        user.Username = username;
        user.DisplayName = displayName;
        IdentityResult updateResult;
        try
        {
            updateResult = await userManager.UpdateAsync(user);
        }
        catch (DbUpdateException exception) when (IsUniqueConstraintViolation(exception))
        {
            return Results.Conflict(new { error = "Username sudah digunakan." });
        }

        if (!updateResult.Succeeded)
        {
            return Results.ValidationProblem(updateResult.Errors
                .GroupBy(error => error.Code)
                .ToDictionary(group => group.Key, group => group.Select(error => error.Description).ToArray()));
        }

        return Results.Ok(ToProfile(user));
    }

    private static async Task<IResult> ChangePasswordAsync(
        ChangePasswordRequest request,
        ClaimsPrincipal principal,
        UserManager<ChatUser> userManager)
    {
        var user = await GetCurrentUserAsync(principal, userManager);
        if (user is null)
        {
            return Results.Unauthorized();
        }

        if (string.IsNullOrWhiteSpace(request.CurrentPassword) ||
            string.IsNullOrWhiteSpace(request.NewPassword))
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["password"] = ["Password saat ini dan password baru wajib diisi."]
            });
        }

        var result = await userManager.ChangePasswordAsync(user, request.CurrentPassword, request.NewPassword);
        if (!result.Succeeded)
        {
            return Results.ValidationProblem(result.Errors
                .GroupBy(error => error.Code)
                .ToDictionary(group => group.Key, group => group.Select(error => error.Description).ToArray()));
        }

        return Results.NoContent();
    }

    private static async Task<IResult> SearchUsersAsync(
        string username,
        ClaimsPrincipal principal,
        AppDbContext db)
    {
        var currentUserId = principal.FindFirstValue(ClaimTypes.NameIdentifier);
        var query = username.Trim().ToLowerInvariant();
        if (currentUserId is null)
        {
            return Results.Unauthorized();
        }

        if (query.Length is < 2 or > 32)
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["username"] = ["Masukkan minimal 2 karakter username."]
            });
        }

        var matches = await db.Users.AsNoTracking()
            .Where(user => user.Id != currentUserId && user.Username.StartsWith(query))
            .OrderBy(user => user.Username)
            .Take(20)
            .Select(user => new UserProfile(user.Id, user.DisplayName, user.Username))
            .ToListAsync();
        return Results.Ok(matches);
    }

    private static async Task<IResult> GetConversationsAsync(
        ClaimsPrincipal principal,
        AppDbContext db,
        UserManager<ChatUser> userManager)
    {
        var userId = principal.FindFirstValue(ClaimTypes.NameIdentifier);
        if (userId is null || await userManager.FindByIdAsync(userId) is null)
        {
            return Results.Unauthorized();
        }

        var conversations = await db.Conversations.AsNoTracking()
            .Where(conversation => conversation.Members.Any(member => member.UserId == userId))
            .Select(conversation => new
            {
                conversation.Id,
                conversation.CreatedAtUtc,
                OtherUser = conversation.Members
                    .Where(member => member.UserId != userId)
                    .Select(member => new UserProfile(member.User!.Id, member.User.DisplayName, member.User.Username))
                    .FirstOrDefault(),
            })
            .ToListAsync();
        var conversationIds = conversations.Select(conversation => conversation.Id).ToArray();
        var latestMessageTimes = await db.Messages.AsNoTracking()
            .Where(message => conversationIds.Contains(message.ConversationId))
            .GroupBy(message => message.ConversationId)
            .Select(group => new
            {
                ConversationId = group.Key,
                SentAtUtc = group.Max(message => message.SentAtUtc)
            })
            .ToDictionaryAsync(item => item.ConversationId, item => item.SentAtUtc);
        var orderedConversations = conversations
            .Select(conversation => new
            {
                conversation.Id,
                conversation.CreatedAtUtc,
                conversation.OtherUser,
                LastMessageAtUtc = latestMessageTimes.GetValueOrDefault(
                    conversation.Id, conversation.CreatedAtUtc)
            })
            .OrderByDescending(conversation => conversation.LastMessageAtUtc);
        return Results.Ok(orderedConversations);
    }

    private static async Task<IResult> CreateConversationAsync(
        CreateConversationRequest request,
        ClaimsPrincipal principal,
        AppDbContext db,
        UserManager<ChatUser> userManager)
    {
        var currentUserId = principal.FindFirstValue(ClaimTypes.NameIdentifier);
        if (currentUserId is null || await userManager.FindByIdAsync(currentUserId) is null)
        {
            return Results.Unauthorized();
        }

        if (string.IsNullOrWhiteSpace(request.Username))
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["username"] = ["Username wajib diisi."]
            });
        }

        var username = request.Username.Trim().ToLowerInvariant();
        var otherUser = await db.Users.SingleOrDefaultAsync(user => user.Username == username);
        if (otherUser is null)
        {
            return Results.NotFound(new { error = "Pengguna tidak ditemukan." });
        }

        if (otherUser.Id == currentUserId)
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["username"] = ["Anda tidak dapat membuat percakapan dengan akun sendiri."]
            });
        }

        var lowId = string.CompareOrdinal(currentUserId, otherUser.Id) < 0 ? currentUserId : otherUser.Id;
        var highId = lowId == currentUserId ? otherUser.Id : currentUserId;
        var conversation = await db.Conversations
            .Include(item => item.Members).ThenInclude(member => member.User)
            .SingleOrDefaultAsync(item => item.UserLowId == lowId && item.UserHighId == highId);
        if (conversation is not null)
        {
            return Results.Ok(ToConversationResponse(conversation, currentUserId));
        }

        conversation = new Conversation
        {
            UserLowId = lowId,
            UserHighId = highId,
            Members =
            [
                new ConversationMember { UserId = lowId },
                new ConversationMember { UserId = highId }
            ]
        };
        db.Conversations.Add(conversation);
        try
        {
            await db.SaveChangesAsync();
        }
        catch (DbUpdateException)
        {
            db.ChangeTracker.Clear();
            var existingConversation = await db.Conversations
                .Include(item => item.Members).ThenInclude(member => member.User)
                .SingleOrDefaultAsync(item => item.UserLowId == lowId && item.UserHighId == highId);
            if (existingConversation is null)
            {
                throw;
            }

            conversation = existingConversation;
        }

        await db.Entry(conversation).Collection(item => item.Members).Query()
            .Include(member => member.User).LoadAsync();
        return Results.Ok(ToConversationResponse(conversation, currentUserId));
    }

    private static async Task<IResult> GetMessagesAsync(
        Guid conversationId,
        int? limit,
        DateTimeOffset? before,
        ClaimsPrincipal principal,
        AppDbContext db)
    {
        var userId = principal.FindFirstValue(ClaimTypes.NameIdentifier);
        if (userId is null)
        {
            return Results.Unauthorized();
        }

        if (!await IsMemberAsync(db, conversationId, userId))
        {
            return Results.NotFound();
        }

        var pageSize = Math.Clamp(limit ?? 50, 1, 100);
        var query = db.Messages.AsNoTracking()
            .Where(message => message.ConversationId == conversationId);
        if (before is not null)
        {
            query = query.Where(message => message.SentAtUtc < before.Value);
        }

        var messages = await query
            .OrderByDescending(message => message.SentAtUtc)
            .ThenByDescending(message => message.Id)
            .Take(pageSize)
            .Select(message => new MessageResponse(
                message.Id,
                message.ConversationId,
                message.SenderId,
                message.Sender!.DisplayName,
                message.Text,
                message.SentAtUtc))
            .ToListAsync();
        messages.Reverse();
        return Results.Ok(messages);
    }

    private static async Task<IResult> SendMessageAsync(
        Guid conversationId,
        SendMessageRequest request,
        ClaimsPrincipal principal,
        AppDbContext db,
        IHubContext<ChatHub> hub)
    {
        var userId = principal.FindFirstValue(ClaimTypes.NameIdentifier);
        if (userId is null)
        {
            return Results.Unauthorized();
        }

        if (!await IsMemberAsync(db, conversationId, userId))
        {
            return Results.NotFound();
        }

        var text = request.Text?.Trim();
        if (string.IsNullOrEmpty(text))
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["text"] = ["Pesan wajib diisi."]
            });
        }

        if (text.Length is < 1 or > 4000)
        {
            return Results.ValidationProblem(new Dictionary<string, string[]>
            {
                ["text"] = ["Pesan harus berisi 1-4000 karakter."]
            });
        }

        var sender = await db.Users.AsNoTracking()
            .Where(user => user.Id == userId)
            .Select(user => new { user.Id, user.DisplayName })
            .SingleAsync();
        var message = new Message
        {
            ConversationId = conversationId,
            SenderId = userId,
            Text = text,
            SentAtUtc = DateTimeOffset.UtcNow
        };
        db.Messages.Add(message);
        await db.SaveChangesAsync();

        var response = new MessageResponse(
            message.Id, conversationId, sender.Id, sender.DisplayName, message.Text, message.SentAtUtc);
        await hub.Clients.Group(ChatHub.ConversationGroup(conversationId)).SendAsync("MessageReceived", response);
        return Results.Created($"/api/conversations/{conversationId}/messages", response);
    }

    private static Task<bool> IsMemberAsync(AppDbContext db, Guid conversationId, string userId) =>
        db.ConversationMembers.AnyAsync(member =>
            member.ConversationId == conversationId && member.UserId == userId);

    private static ConversationResponse ToConversationResponse(Conversation conversation, string currentUserId)
    {
        var otherUser = conversation.Members.Single(member => member.UserId != currentUserId).User!;
        return new ConversationResponse(
            conversation.Id,
            new UserProfile(otherUser.Id, otherUser.DisplayName, otherUser.Username),
            conversation.CreatedAtUtc);
    }

    private static async Task<ChatUser?> GetCurrentUserAsync(
        ClaimsPrincipal principal,
        UserManager<ChatUser> userManager)
    {
        var userId = principal.FindFirstValue(ClaimTypes.NameIdentifier);
        return userId is null ? null : await userManager.FindByIdAsync(userId);
    }

    private static bool IsUsernameCharacter(char character) =>
        char.IsAsciiLetterOrDigit(character) || character is '_' or '.';

    private static bool IsUniqueConstraintViolation(DbUpdateException exception) =>
        exception.InnerException is PostgresException
        {
            SqlState: PostgresErrorCodes.UniqueViolation
        };

    private static UserProfile ToProfile(ChatUser user) =>
        new(user.Id, user.DisplayName, user.Username);

    private static string CreateToken(ChatUser user, IConfiguration configuration)
    {
        var key = configuration["Jwt:Key"];
        if (string.IsNullOrWhiteSpace(key) || Encoding.UTF8.GetByteCount(key) < 32)
        {
            throw new InvalidOperationException("JWT signing key must be configured with at least 32 bytes.");
        }

        var credentials = new SigningCredentials(
            new SymmetricSecurityKey(Encoding.UTF8.GetBytes(key)),
            SecurityAlgorithms.HmacSha256);
        var token = new JwtSecurityToken(
            issuer: configuration["Jwt:Issuer"] ?? "OnlineChat",
            audience: configuration["Jwt:Audience"] ?? "OnlineChat.Client",
            claims:
            [
                new Claim(ClaimTypes.NameIdentifier, user.Id),
                new Claim(ClaimTypes.Email, user.Email ?? string.Empty),
                new Claim("username", user.Username),
                new Claim("display_name", user.DisplayName)
            ],
            expires: DateTime.UtcNow.AddHours(12),
            signingCredentials: credentials);
        return new JwtSecurityTokenHandler().WriteToken(token);
    }
}

public sealed record RegisterRequest(string? Email, string? DisplayName, string? Username, string? Password);
public sealed record LoginRequest(string? Email, string? Password);
public sealed record UpdateProfileRequest(string? DisplayName, string? Username);
public sealed record ChangePasswordRequest(string? CurrentPassword, string? NewPassword);
public sealed record CreateConversationRequest(string? Username);
public sealed record SendMessageRequest(string? Text);
public sealed record UserProfile(string Id, string DisplayName, string Username);
public sealed record AuthResponse(string Token, UserProfile User);
public sealed record ConversationResponse(Guid Id, UserProfile OtherUser, DateTimeOffset CreatedAtUtc);
public sealed record MessageResponse(
    Guid Id,
    Guid ConversationId,
    string SenderId,
    string SenderDisplayName,
    string Text,
    DateTimeOffset SentAtUtc);
